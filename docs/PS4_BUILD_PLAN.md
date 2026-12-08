# PS4 Build Investigation Plan

## Current verified state
- The Python read-only audit prototype is committed.
- The GitHub Actions test workflow completed successfully for the current test commit.
- No PS4 executable (ELF/SELF) or installable PKG has been produced yet.

## Candidate toolchain
OpenOrbis PS4 Toolchain is the candidate homebrew toolchain:
https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain

Its upstream documentation describes clang/LLD, the `OO_PS4_TOOLCHAIN` environment variable, PS4 headers/stubs, and separate packaging utilities. The project also publishes release archives.

## Build strategy
1. Use a GitHub-hosted Ubuntu x86_64 runner for the first build investigation. The Android/Termux environment previously used by the project is AArch64 and is not assumed to run the upstream Linux x86_64 tool binaries.
2. Pin a specific upstream release/tag and verify its archive checksums or published provenance before use.
3. Confirm all required tools exist: clang, lld, create-eboot/create-fself, create-gp4, and a supported PKG packager.
4. Build a minimal harmless homebrew sample first. Do not implement disk scanning or deletion in this first native build.
5. Verify the produced executable and package metadata before publishing any artifact.
6. Test installation and launch on the intended PS4 firmware/setup before describing a PKG as compatible.

## Safety boundary
- The current Python scanner only scans a host directory. It does not access a PS4 internal HDD.
- Do not infer safe-to-delete status from extensions such as .tmp or .bak.
- Never delete system, GoldHEN, game, or savedata files.
- Any future cleanup feature must start in read-only mode and require explicit confirmation for each narrowly defined operation.
- No automatic bulk deletion.

## Firmware compatibility
The project target is PS4 firmware 9.00 with GoldHEN, but compatibility is not established merely by compiling with a homebrew toolchain. Runtime APIs, permissions, package metadata, and actual device testing must be verified independently.
