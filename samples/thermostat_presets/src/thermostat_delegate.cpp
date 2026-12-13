/*
 * Copyright (c) 2024 Project CHIP Authors
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "thermostat_delegate.h"

#include <app-common/zap-generated/attributes/Accessors.h>
#include <app-common/zap-generated/callback.h>
#include <app/clusters/thermostat-server/thermostat-server.h>
#include <app/reporting/reporting.h>
#include <lib/support/CodeUtils.h>
#include <lib/support/Span.h>
#include <lib/support/logging/CHIPLogging.h>

#include <cstring>

using namespace chip;
using namespace chip::app;
using namespace chip::app::Clusters::Thermostat;
using namespace chip::app::Clusters::Thermostat::Structs;
using chip::Protocols::InteractionModel::Status;

namespace
{

struct BuiltInPreset {
	PresetScenarioEnum scenario;
	int16_t heatingSetpoint; /* 0.01 °C */
	int16_t coolingSetpoint; /* 0.01 °C */
};

/*
 * Built-in presets. The heating and cooling setpoints of each preset are at
 * least MinSetpointDeadBand (2.5 °C) apart, and within the setpoint limits of
 * the ZAP file (heating 7-30 °C, cooling 16-32 °C).
 */
constexpr BuiltInPreset kBuiltInPresets[] = {
	{ PresetScenarioEnum::kOccupied, 2000, 2600 },
	{ PresetScenarioEnum::kUnoccupied, 1600, 3000 },
	{ PresetScenarioEnum::kSleep, 1800, 2800 },
};

/* Handle of the preset of a given scenario: one preset of each type is supported, so the scenario is unique. */
void SetHandleFromScenario(PresetStructWithOwnedMembers &preset)
{
	const uint8_t handle[] = { static_cast<uint8_t>(preset.GetPresetScenario()) };
	preset.SetPresetHandle(DataModel::MakeNullable(ByteSpan(handle)));
}

} // namespace

PresetsDelegate::PresetsDelegate()
{
	static_assert(MATTER_ARRAY_SIZE(kBuiltInPresets) <= kMaxPresets);

	for (const BuiltInPreset &builtIn : kBuiltInPresets) {
		PresetStructWithOwnedMembers &preset = mPresets[mPresetCount++];
		preset.SetPresetScenario(builtIn.scenario);
		SetHandleFromScenario(preset);
		preset.SetName(NullOptional);
		preset.SetHeatingSetpoint(MakeOptional(builtIn.heatingSetpoint));
		preset.SetCoolingSetpoint(MakeOptional(builtIn.coolingSetpoint));
		preset.SetBuiltIn(DataModel::MakeNullable(true));
	}
	memset(mActivePresetHandle, 0, sizeof(mActivePresetHandle));
}

std::optional<System::Clock::Milliseconds16> PresetsDelegate::GetMaxAtomicWriteTimeout(AttributeId attributeId)
{
	if (attributeId == Attributes::Presets::Id) {
		/* Time given to a client to edit the presets in an atomic write. */
		return std::chrono::milliseconds(3000);
	}
	return std::nullopt;
}

CHIP_ERROR PresetsDelegate::GetPresetTypeAtIndex(size_t index, PresetTypeStruct::Type &presetType)
{
	static const PresetTypeStruct::Type kPresetTypes[kNumberOfPresetTypes] = {
		{ .presetScenario = PresetScenarioEnum::kOccupied,
		  .numberOfPresets = kMaxPresetsPerType,
		  .presetTypeFeatures = to_underlying(PresetTypeFeaturesBitmap::kAutomatic) },
		{ .presetScenario = PresetScenarioEnum::kUnoccupied,
		  .numberOfPresets = kMaxPresetsPerType,
		  .presetTypeFeatures = to_underlying(PresetTypeFeaturesBitmap::kAutomatic) },
		{ .presetScenario = PresetScenarioEnum::kSleep,
		  .numberOfPresets = kMaxPresetsPerType,
		  .presetTypeFeatures = to_underlying(PresetTypeFeaturesBitmap::kSupportsNames) },
		{ .presetScenario = PresetScenarioEnum::kWake,
		  .numberOfPresets = kMaxPresetsPerType,
		  .presetTypeFeatures = to_underlying(PresetTypeFeaturesBitmap::kSupportsNames) },
		{ .presetScenario = PresetScenarioEnum::kVacation,
		  .numberOfPresets = kMaxPresetsPerType,
		  .presetTypeFeatures = to_underlying(PresetTypeFeaturesBitmap::kSupportsNames) },
		{ .presetScenario = PresetScenarioEnum::kUserDefined,
		  .numberOfPresets = kMaxPresetsPerType,
		  .presetTypeFeatures = to_underlying(PresetTypeFeaturesBitmap::kSupportsNames) },
	};

	VerifyOrReturnError(index < MATTER_ARRAY_SIZE(kPresetTypes), CHIP_ERROR_PROVIDER_LIST_EXHAUSTED);
	presetType = kPresetTypes[index];
	return CHIP_NO_ERROR;
}

CHIP_ERROR PresetsDelegate::GetPresetAtIndex(size_t index, PresetStructWithOwnedMembers &preset)
{
	VerifyOrReturnError(index < mPresetCount, CHIP_ERROR_PROVIDER_LIST_EXHAUSTED);
	preset = mPresets[index];
	return CHIP_NO_ERROR;
}

CHIP_ERROR PresetsDelegate::GetActivePresetHandle(DataModel::Nullable<MutableByteSpan> &activePresetHandle)
{
	if (mActivePresetHandleSize == 0) {
		activePresetHandle.SetNull();
		return CHIP_NO_ERROR;
	}
	return CopySpanToMutableSpan(ByteSpan(mActivePresetHandle, mActivePresetHandleSize),
				     activePresetHandle.Value());
}

CHIP_ERROR PresetsDelegate::SetActivePresetHandle(const DataModel::Nullable<ByteSpan> &newActivePresetHandle)
{
	if (newActivePresetHandle.IsNull()) {
		/* Called by the cluster server, which reports the attribute change itself. */
		mActivePresetHandleSize = 0;
		ChipLogProgress(Zcl, "Active preset cleared");
		return CHIP_NO_ERROR;
	}

	const ByteSpan &handle = newActivePresetHandle.Value();
	VerifyOrReturnError(handle.size() <= sizeof(mActivePresetHandle), CHIP_ERROR_NO_MEMORY);

	/* The cluster server has already checked that the handle is in the Presets list. */
	const PresetStructWithOwnedMembers *preset = FindPreset(handle);
	VerifyOrReturnError(preset != nullptr, CHIP_ERROR_NOT_FOUND);

	memcpy(mActivePresetHandle, handle.data(), handle.size());
	mActivePresetHandleSize = handle.size();
	ChipLogProgress(Zcl, "Active preset: scenario %u", to_underlying(preset->GetPresetScenario()));

	ApplySetpoints(*preset);
	return CHIP_NO_ERROR;
}

void PresetsDelegate::InitializePendingPresets()
{
	for (mPendingPresetCount = 0; mPendingPresetCount < mPresetCount; mPendingPresetCount++) {
		mPendingPresets[mPendingPresetCount] = mPresets[mPendingPresetCount];
	}
}

CHIP_ERROR PresetsDelegate::AppendToPendingPresetList(const PresetStructWithOwnedMembers &preset)
{
	VerifyOrReturnError(mPendingPresetCount < kMaxPresets, CHIP_ERROR_WRITE_FAILED);

	PresetStructWithOwnedMembers &pending = mPendingPresets[mPendingPresetCount];
	pending = preset;
	if (pending.GetPresetHandle().IsNull()) {
		SetHandleFromScenario(pending);
	}
	mPendingPresetCount++;
	return CHIP_NO_ERROR;
}

CHIP_ERROR PresetsDelegate::GetPendingPresetAtIndex(size_t index, PresetStructWithOwnedMembers &preset)
{
	VerifyOrReturnError(index < mPendingPresetCount, CHIP_ERROR_PROVIDER_LIST_EXHAUSTED);
	preset = mPendingPresets[index];
	return CHIP_NO_ERROR;
}

CHIP_ERROR PresetsDelegate::CommitPendingPresets()
{
	for (mPresetCount = 0; mPresetCount < mPendingPresetCount; mPresetCount++) {
		mPresets[mPresetCount] = mPendingPresets[mPresetCount];
	}

	/* If the active preset was edited, apply its new setpoints. */
	if (mActivePresetHandleSize != 0) {
		const PresetStructWithOwnedMembers *active =
			FindPreset(ByteSpan(mActivePresetHandle, mActivePresetHandleSize));
		if (active != nullptr) {
			ApplySetpoints(*active);
		} else {
			ClearActivePreset();
		}
	}
	return CHIP_NO_ERROR;
}

void PresetsDelegate::OnSetpointChanged(EndpointId endpoint, AttributeId attributeId)
{
	VerifyOrReturn(endpoint == mEndpoint && mActivePresetHandleSize != 0);

	const PresetStructWithOwnedMembers *active =
		FindPreset(ByteSpan(mActivePresetHandle, mActivePresetHandleSize));
	if (active == nullptr) {
		ClearActivePreset();
		return;
	}

	Optional<int16_t> presetSetpoint;
	int16_t setpoint = 0;
	Status status;
	if (attributeId == Attributes::OccupiedHeatingSetpoint::Id) {
		presetSetpoint = active->GetHeatingSetpoint();
		status = Attributes::OccupiedHeatingSetpoint::Get(endpoint, &setpoint);
	} else if (attributeId == Attributes::OccupiedCoolingSetpoint::Id) {
		presetSetpoint = active->GetCoolingSetpoint();
		status = Attributes::OccupiedCoolingSetpoint::Get(endpoint, &setpoint);
	} else {
		return;
	}

	/*
	 * Applying a preset writes its own setpoints, which match. A preset without a value for
	 * this setpoint does not control it, so changing it keeps the preset active.
	 */
	VerifyOrReturn(status == Status::Success && presetSetpoint.HasValue());
	if (setpoint != presetSetpoint.Value()) {
		ChipLogProgress(Zcl, "Setpoint changed outside of the active preset");
		ClearActivePreset();
	}
}

void PresetsDelegate::ClearActivePreset()
{
	mActivePresetHandleSize = 0;
	ChipLogProgress(Zcl, "Active preset cleared");
	/* Notify subscribers: this change does not come from the cluster server. */
	MatterReportingAttributeChangeCallback(mEndpoint, Clusters::Thermostat::Id,
					       Attributes::ActivePresetHandle::Id);
}

const PresetStructWithOwnedMembers *PresetsDelegate::FindPreset(const ByteSpan &handle) const
{
	for (uint8_t i = 0; i < mPresetCount; i++) {
		const DataModel::Nullable<ByteSpan> presetHandle = mPresets[i].GetPresetHandle();
		if (!presetHandle.IsNull() && presetHandle.Value().data_equal(handle)) {
			return &mPresets[i];
		}
	}
	return nullptr;
}

void PresetsDelegate::ApplySetpoints(const PresetStructWithOwnedMembers &preset)
{
	const Optional<int16_t> heating = preset.GetHeatingSetpoint();
	const Optional<int16_t> cooling = preset.GetCoolingSetpoint();

	auto setHeating = [&] {
		if (heating.HasValue()) {
			Status status = Attributes::OccupiedHeatingSetpoint::Set(mEndpoint, heating.Value());
			if (status != Status::Success) {
				ChipLogError(Zcl, "Cannot apply preset heating setpoint: 0x%x", to_underlying(status));
			}
		}
	};
	auto setCooling = [&] {
		if (cooling.HasValue()) {
			Status status = Attributes::OccupiedCoolingSetpoint::Set(mEndpoint, cooling.Value());
			if (status != Status::Success) {
				ChipLogError(Zcl, "Cannot apply preset cooling setpoint: 0x%x", to_underlying(status));
			}
		}
	};

	/*
	 * The cluster server rejects a setpoint that breaks MinSetpointDeadBand with the other
	 * setpoint. When the cooling setpoint goes up, set it first so that a higher heating
	 * setpoint fits; otherwise set the heating setpoint first.
	 */
	int16_t currentCooling = 0;
	const bool coolingGoesUp = cooling.HasValue() &&
				   Attributes::OccupiedCoolingSetpoint::Get(mEndpoint, &currentCooling) ==
					   Status::Success &&
				   cooling.Value() > currentCooling;
	if (coolingGoesUp) {
		setCooling();
		setHeating();
	} else {
		setHeating();
		setCooling();
	}
}

void emberAfThermostatClusterInitCallback(EndpointId endpoint)
{
	PresetsDelegate &delegate = PresetsDelegate::Instance();
	delegate.SetEndpoint(endpoint);
	SetDefaultDelegate(endpoint, &delegate);
}
