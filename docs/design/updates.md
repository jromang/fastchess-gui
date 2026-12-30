# Fastchess-GUI updates

The implementation adapts [RookStudio's updater](https://github.com/jromang/rookstudio/blob/main/docs/design/updates.md)
to Fastchess-GUI. The user guide describes the three choices in Settings. Existing profiles keep their notification
preference. Automatic downloads require an explicit choice.

## Publishing a version

The first version with the updater needs to be unpacked manually. Use an official archive and keep its file list.
The command-line fastchess binary, builds from source and third-party packages are outside the update process.

1. Match the project version in CMakeLists.txt to the version in the release tag. The tag has a leading `v`.
2. Run the usual release workflow in `.github/workflows/gui.yml` by pushing a version tag. The release job uses
   the GitHub environment `release`, restricted to tags matching `v*`. Keep this restriction when changing the job.
3. Check that the release includes the three archives, `SHA256SUMS.txt` and the detached Ed25519 signature
   `SHA256SUMS.txt.sig`. Keep published releases immutable. Ship corrections with a new version number.

The signing key lives in the environment secret `UPDATE_KEY`. The maintainer keeps a separate private backup.
The workflow checks that the public key matches one in `publicKeys()` before publishing. The client fetches the
checksum list and signature over HTTPS and verifies them with Monocypher before downloading an archive. The signed
name includes the platform and version. The program checks the archive's SHA-256 before extraction.
Signing protects against replacement of release assets. Anyone authorized to publish arbitrary code under a
release tag can also change the workflow. Restrict permission to push release tags accordingly.

## Rotating keys

1. Generate a fresh pair in a private directory outside the repository. Use `umask 077` and
   `openssl genpkey -algorithm ed25519 -out new-key.pem`.
2. Print the public half with `openssl pkey -in new-key.pem -pubout -outform DER | tail -c 32 | xxd -p -c 64`.
3. Add it alongside the old public key in `gui/src/self_update.cpp`. Publish a transition release signed by the
   old key so existing installations learn the new key.
4. Replace the environment secret with the new private key. Remove the old public key in a later release.
   Clients missing the transition release will need a manual download. After a compromise, retire the key
   immediately and distribute a trusted replacement manually.

## Installation and recovery

The workflow creates `FILES.txt` with `tools/file_list.py`. On Linux and Windows it lists the application's
files relative to the archive's top directory. Keep these paths short and use the workflow's regular-file tar
and ZIP formats. On macOS the list goes in Contents/Resources before signing the bundle. The updater uses
`ditto` and verifies the bundle with `codesign` before exchanging the app as a unit.

The updater stages files beside the program in `.fastchess-gui-update`. A partial archive in `download/`
can resume with an HTTP range request. After verification the new files move from `new.part/` to `new/`.
The previous files remain in `previous/` until the next installation. The installation exchanges only
release files, with the executable last. The portable profile, books and engines stay in place.

Each window and headless tournament holds an `InUse` lock. Installation waits until the program is alone,
at shutdown or on a later launch. A journal in `state.json` lets the next launch finish an interrupted
exchange or restore the previous files. Keep the installation folder private to trusted users. On filesystems
without atomic replacement, a power loss between renames may require restoring the executable from
`previous/` or unpacking an official archive again.

## Tests

Run `tools/run_tests.py build/fastchess-gui-tests -tc='update:*,new version:*'`. The tests use temporary
folders, an HTTP server on loopback and test keys. They exercise interruptions, wrong signatures, rollback,
portable files, running executables and platform-specific replacement. Set `FCG_NET_TESTS=1` to include a
live check of GitHub's latest release.
