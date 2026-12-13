#!/bin/bash
# Set up the nRF Connect SDK environment in the current shell.
#
# Usage (must be sourced, not executed):
#   source scripts/ncs-env.sh            # uses NCS v3.4.1
#   NCS_VERSION=v3.3.0 source scripts/ncs-env.sh
#
# Overridable variables:
#   NCS_VERSION  NCS version to use (default: v3.4.1)
#   NCS_ROOT     Install root of NCS and toolchains (default: /opt/nordic/ncs)

if [ -n "$BASH_VERSION" ] && [ "${BASH_SOURCE[0]}" = "$0" ]; then
    echo "Error: this script must be sourced: source $0" >&2
    exit 1
fi
if [ -n "$ZSH_VERSION" ] && [[ "$ZSH_EVAL_CONTEXT" != *:file* ]]; then
    echo "Error: this script must be sourced: source scripts/ncs-env.sh" >&2
    return 1 2>/dev/null || exit 1
fi

_ncs_setup() {
    local version="${NCS_VERSION:-v3.4.1}"
    local root="${NCS_ROOT:-/opt/nordic/ncs}"
    local sdk="$root/$version"
    local index="$root/toolchains/toolchains.json"

    if [ ! -f "$sdk/zephyr/zephyr-env.sh" ]; then
        echo "Error: NCS $version not found in $sdk" >&2
        return 1
    fi
    if [ ! -f "$index" ]; then
        echo "Error: toolchain index not found: $index" >&2
        return 1
    fi

    # Find the toolchain bundle that lists this NCS version.
    local bundle
    bundle=$(python3 - "$index" "$version" <<'EOF'
import json, sys
index, version = sys.argv[1], sys.argv[2]
for entry in json.load(open(index)):
    for tc in entry.get("toolchains", []):
        if version in tc.get("ncs_versions", []):
            print(tc["identifier"]["bundle_id"])
            sys.exit(0)
sys.exit(1)
EOF
    ) || {
        echo "Error: no toolchain installed for NCS $version" >&2
        return 1
    }

    local tc="$root/toolchains/$bundle"
    local git_dir
    git_dir=$(ls -d "$tc"/Cellar/git/*/ 2>/dev/null | tail -n 1)
    git_dir="${git_dir%/}"

    export PATH="$tc/bin:$tc/usr/bin:$tc/usr/local/bin:$tc/opt/bin:$tc/opt/nanopb/generator-bin:$tc/nrfutil/bin:$tc/opt/zephyr-sdk/gnu/arm-zephyr-eabi/bin:$tc/opt/zephyr-sdk/gnu/riscv64-zephyr-elf/bin:$PATH"
    if [ -n "$git_dir" ]; then
        export GIT_EXEC_PATH="$git_dir/libexec/git-core"
        export GIT_TEMPLATE_DIR="$git_dir/share/git-core/templates"
    fi
    export NRFUTIL_HOME="$tc/nrfutil/home"
    export ZEPHYR_TOOLCHAIN_VARIANT=zephyr/gnu
    export ZEPHYR_SDK_INSTALL_DIR="$tc/opt/zephyr-sdk"

    # shellcheck disable=SC1091
    source "$sdk/zephyr/zephyr-env.sh"

    echo "NCS $version ready"
    echo "  ZEPHYR_BASE = $ZEPHYR_BASE"
    echo "  toolchain   = $tc"
    echo "  west        = $(command -v west)"
}

_ncs_setup
_ncs_status=$?
unset -f _ncs_setup
return $_ncs_status
