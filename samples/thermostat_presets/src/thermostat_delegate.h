/*
 * Copyright (c) 2024 Project CHIP Authors
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Thermostat delegate supporting the Presets feature. Adapted from
 * examples/thermostat/thermostat-common in the Matter SDK (connectedhomeip),
 * reduced to presets, and applying the setpoints of a preset when it becomes
 * active.
 */

#pragma once

#include <app/clusters/thermostat-server/thermostat-delegate.h>

namespace chip::app::Clusters::Thermostat
{

class PresetsDelegate : public Delegate {
public:
	/* One preset of each type: Occupied, Unoccupied, Sleep, Wake, Vacation, UserDefined. */
	static constexpr uint8_t kNumberOfPresetTypes = 6;
	static constexpr uint8_t kMaxPresetsPerType = 1;
	static constexpr uint8_t kMaxPresets = kNumberOfPresetTypes * kMaxPresetsPerType;

	static PresetsDelegate &Instance()
	{
		static PresetsDelegate sInstance;
		return sInstance;
	}

	void SetEndpoint(EndpointId endpoint) { mEndpoint = endpoint; }

	/*
	 * Call after OccupiedHeatingSetpoint or OccupiedCoolingSetpoint changed. If the new value
	 * differs from the setpoint of the active preset (the setpoint was changed directly, for
	 * example with a write or the SetpointRaiseLower command), the active preset is cleared.
	 */
	void OnSetpointChanged(EndpointId endpoint, AttributeId attributeId);

	/* Presets */
	std::optional<System::Clock::Milliseconds16> GetMaxAtomicWriteTimeout(AttributeId attributeId) override;
	CHIP_ERROR GetPresetTypeAtIndex(size_t index, Structs::PresetTypeStruct::Type &presetType) override;
	uint8_t GetNumberOfPresets() override { return kMaxPresets; }
	CHIP_ERROR GetPresetAtIndex(size_t index, PresetStructWithOwnedMembers &preset) override;
	CHIP_ERROR GetActivePresetHandle(DataModel::Nullable<MutableByteSpan> &activePresetHandle) override;
	CHIP_ERROR SetActivePresetHandle(const DataModel::Nullable<ByteSpan> &newActivePresetHandle) override;
	void InitializePendingPresets() override;
	CHIP_ERROR AppendToPendingPresetList(const PresetStructWithOwnedMembers &preset) override;
	CHIP_ERROR GetPendingPresetAtIndex(size_t index, PresetStructWithOwnedMembers &preset) override;
	CHIP_ERROR CommitPendingPresets() override;
	void ClearPendingPresetList() override { mPendingPresetCount = 0; }

	/* Thermostat suggestions and schedules are not supported (features disabled in the ZAP file). */
	uint8_t GetMaxThermostatSuggestions() override { return 0; }
	uint8_t GetNumberOfThermostatSuggestions() override { return 0; }
	CHIP_ERROR GetThermostatSuggestionAtIndex(size_t, ThermostatSuggestionStructWithOwnedMembers &) override
	{
		return CHIP_ERROR_PROVIDER_LIST_EXHAUSTED;
	}
	void GetCurrentThermostatSuggestion(
		DataModel::Nullable<ThermostatSuggestionStructWithOwnedMembers> &currentThermostatSuggestion) override
	{
		currentThermostatSuggestion.SetNull();
	}
	DataModel::Nullable<ThermostatSuggestionNotFollowingReasonBitmap>
	GetThermostatSuggestionNotFollowingReason() override
	{
		return DataModel::NullNullable;
	}
	CHIP_ERROR AppendToThermostatSuggestionsList(const Structs::ThermostatSuggestionStruct::Type &) override
	{
		return CHIP_ERROR_NOT_IMPLEMENTED;
	}
	CHIP_ERROR RemoveFromThermostatSuggestionsList(size_t) override { return CHIP_ERROR_NOT_IMPLEMENTED; }
	CHIP_ERROR GetUniqueID(uint8_t &) override { return CHIP_ERROR_NOT_IMPLEMENTED; }
	CHIP_ERROR ReEvaluateCurrentSuggestion() override { return CHIP_NO_ERROR; }
	CHIP_ERROR GetScheduleTypeAtIndex(size_t, Structs::ScheduleTypeStruct::Type &) override
	{
		return CHIP_ERROR_PROVIDER_LIST_EXHAUSTED;
	}

private:
	PresetsDelegate();

	const PresetStructWithOwnedMembers *FindPreset(const ByteSpan &handle) const;
	void ClearActivePreset();
	void ApplySetpoints(const PresetStructWithOwnedMembers &preset);

	EndpointId mEndpoint = 1;

	PresetStructWithOwnedMembers mPresets[kMaxPresets];
	uint8_t mPresetCount = 0;
	PresetStructWithOwnedMembers mPendingPresets[kMaxPresets];
	uint8_t mPendingPresetCount = 0;

	uint8_t mActivePresetHandle[kPresetHandleSize];
	size_t mActivePresetHandleSize = 0;
};

} // namespace chip::app::Clusters::Thermostat
