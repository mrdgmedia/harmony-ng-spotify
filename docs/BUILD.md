# Build and test

Run the host tests from a Linux development machine with Python 3, GCC, make, zlib development headers, tar, and curl. Tests use local mock traffic and never contact a live hub or Spotify.

From this repository's root, populate the ignored upstream source directory and run the tests:

```sh
ref=775b8b6e397ddd47f535cca97d1b6f6a2042e741
curl -fL "https://codeload.github.com/iranl/harmony-ng/tar.gz/$ref" -o /tmp/harmony-ng-source.tar.gz
tar -xzf /tmp/harmony-ng-source.tar.gz -C art-radio
sh test.sh
```

The runner stages native sources, compiles the Hub and Touch code for host tests, verifies the cover codec and radio session, then exercises the signed router and native handlers using mocks. To clear the generated staging tree, move paired-native/source/ out of the way before rerunning.

The original target application build entry points are paired-native/build.sh and spotify-radio-candidate/build.sh. They require ARMv5 and MIPS32 uClibc toolchains at the paths specified in the scripts, and the router also needs a MIPS static zlib. Toolchains and compiled files are deliberately excluded. The runtime additionally needs the Hub-compatible HTTPS helper and a trusted CA bundle. Reproducing the complete release build and packaging that runtime from a clean machine is a release gate; host tests alone do not establish reproducibility.
