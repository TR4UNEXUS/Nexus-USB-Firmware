# SaltyNX Games Only for Nexus NX5

All five NX5 packs include this filtered build of [SaltyNX 2.1.4](https://github.com/masagrator/SaltyNX/tree/6d4b27255fe350fd349483430d42da770ea3d982). SaltyNX is separate from the USB service. The filter is intended to avoid the keyboard freeze seen in homebrew.

The module uses the 9,703 base IDs in `games_only_ids.inc`, selected from the [public Nexus title catalogue](https://github.com/TR4UNEXUS/Nexus-USB-HATS/blob/11785ec2918e64fccf945c4f4d7ac675096c0dd1/repair/titles/catalogue.json). It skips applets, detected homebrew, unknown titles and failed lookups. Existing SaltyNX exceptions still apply. A title absent from the list can run without SaltyNX features.

## Rebuild

Use a clean Linux or WSL environment with devkitA64, libnx, Switch tools, GNU Make, Python 3 and a host C compiler. The NX5 build used GCC 15.2 and libnx revision `b156b4774fb2df7b93402169509266da7547fc4c`. Run from this folder.

```sh
set -eu
scratch=$(mktemp -d)
git clone --depth 1 --branch 2.1.4 https://github.com/masagrator/SaltyNX.git "$scratch/upstream"
test "$(git -C "$scratch/upstream" rev-parse HEAD)" = 6d4b27255fe350fd349483430d42da770ea3d982
git -C "$scratch/upstream" archive HEAD version.mk saltysd_proc | tar -x -C "$scratch"
cp -r . "$scratch/filter"
python3 "$scratch/filter/filter.py" "$scratch"
python3 "$scratch/filter/test_gate.py" "$scratch"
make -j1 -C "$scratch/saltysd_proc"
sha256sum "$scratch/saltysd_proc/saltynx_proc.nsp"
```

The pack places the resulting NSP at `atmosphere/contents/0000000000534C56/exefs.nsp` alongside the matching upstream files. Release SHA-256 is `ed1c4e14fd1a79321f30095993c83b360267ad05fe32d28987035812cfbe4c02`. The ELF build ID can vary across build directories.

## Console checks

Try the DBI keyboard and a Sphaira search from both Album and a title override. Also try a supported game, close it and open a second game. The automated tests simulate these decisions. Console behaviour still needs confirmation. To disable SaltyNX temporarily, shut down, rename `atmosphere/contents/0000000000534C56/flags/boot2.flag` to `boot2.flag.off`, then restart. Restore the original filename and reboot to enable it.
