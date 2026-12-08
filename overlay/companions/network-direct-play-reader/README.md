# Nexus network Direct Play reader

NX4 uses this service to read the selected game from an SMB or NFS share. Nexus Manager saves the connection settings on the console.

Build the Switch Manager libraries first with devkitPro. The public [Switch Manager source](https://github.com/TR4UNEXUS/Nexus-Manager-Source) is in its `app` directory. Set `NEXUS_MANAGER_SOURCE` to its absolute path and run `make` here. Set `NEXUS_MANAGER_BUILD` if your CMake build directory differs from `build/NexusPorts`.

The release pack ships the reader as `atmosphere/contents/420000004E585250/exefs.nsp` with an empty `flags/boot2.flag`. Library licence notices accompany it under `switch/nexusmanager/licenses/network-reader/`.
