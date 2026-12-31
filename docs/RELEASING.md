# Releasing Workbench 3D

A release is one git tag. `.github/workflows/ci.yml` builds the Windows installer
and portable ZIP plus a Linux x86_64 archive, then publishes them under the tag's
name. The tag is the release interface, and it must match the project version.

## What a release is

- `project(Workbench VERSION X.Y.Z ...)` in `CMakeLists.txt` is the version. It
  names the artefacts (`Workbench 3D-X.Y.Z-win64.exe` and
  `Workbench 3D-X.Y.Z-Linux.tar.gz`), and the release job refuses a tag that does not
  match it.
- The tag is `vX.Y.Z`, annotated, on `main`.
- Nothing else is stamped: the binary carries no version string, and About reads
  the same number from the project.

## Version scheme

- The project is at **0.x**: the minor number goes up for a release (0.3.0), the
  patch number for a fix release (0.2.1).
- The published releases are `v0.1.0` and `v0.2.0`.
- The `v1.x` tags are local-only and were never published: `v1.0.1` and `v1.0.2`
  pointed at commits on no branch and were deleted (session 567); `v1.0.0`,
  `v1.1.0` and `v1.1.1` are ancestors of `dev` and `main` but exist only in the
  local clone. Do not reuse a 1.x number: anyone who saw a 1.x build would read a
  later release as older.

## Before the tag

1. Bump the version in `CMakeLists.txt` if this release is not the same number.
2. Run the checks the CI jobs run, on the tree that will be tagged:

   ```bash
   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
   cmake --build build
   cd build && ctest --output-on-failure
   ```

3. Exercise the packaging path locally. Linux writes a tarball; Windows writes
   the NSIS installer and a ZIP, and needs `makensis` on `PATH`
   (`choco install nsis`). The Linux archive requires Qt 6 runtime libraries and
   an OpenGL 3.3-capable driver on the target machine.

   ```bash
   cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release
   cmake --build build-release
   cd build-release && cpack
   ```

   A Linux `cpack` here proves the install rules and the version stamping, not
   the Windows deploy script, which only runs there.
4. Update `docs/STATUS.md` so the tag has a written account of what it contains.

## The tag

```bash
git tag -a vX.Y.Z -m "Workbench 3D X.Y.Z"
git push origin vX.Y.Z
```

Three jobs run for a version tag: `installer` (Windows Release build and CPack),
`linux-package` (Linux Release build and CPack), and then `release`, which gathers
both artefacts and creates a GitHub Release with generated notes. The `installer`
job runs on every push to `main` too, but its artefacts expire —
the release job exists to make them permanent, which is why nothing on the
Releases page existed before the first tag.

If the release job fails on the version check, the tag is wrong: delete it
locally and remotely, fix `CMakeLists.txt`, tag again. The `installer` artefact
from the failed run stays on that run's page for a while, so a wrong first tag
costs nothing but the run.

## Known gaps

- **The binaries are unsigned.** Windows SmartScreen shows a warning on first
  run for anyone who downloads the installer. The SignPath Foundation
  application was declined, so the pipeline's signing steps stay skipped and the
  artefacts remain unsigned; the fallback is an open-source certificate from
  Certum, tracked in `docs/ROADMAP.md` task 10. The download page has to say so
  either way. Note that an EV
  certificate no longer bypasses SmartScreen (Microsoft removed the EV-specific
  OID in 2024), so reputation now accrues from the file hash and a consistent
  publisher identity rather than from the certificate class. The options and
  their costs are in `docs/ROADMAP.md`, task 10.
- **macOS is not built.** The project is Qt and would configure on a Mac, but no
  CI job tries it and no bundle is produced; `CPACK_GENERATOR` falls through to
  `TGZ` there.
- **The Linux archive is not self-contained.** The target machine needs Qt 6
  runtime libraries and an OpenGL 3.3-capable driver.
- **Checksums are published but not signed.** The release job writes
  `SHA256SUMS.txt` over the artefacts before it creates the Release, so a
  download can be compared against it — but the file itself is not signed, so it
  only detects a damaged or substituted download, not a compromised release.
- **The NSIS installer is not verified after it is built.** The job fails when
  the artefacts it uploads are missing, which catches a silent `makensis`
  failure, but no run has installed the result and launched it on a clean
  machine.
