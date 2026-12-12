# libretro core

CI builds the [PCSX-ReARMed](https://github.com/libretro/pcsx_rearmed) libretro
core and copies the resulting `libretro.so` into this directory:

```
jniLibs/arm64-v8a/libretro.so
```

`CMakeLists.txt` links it as an imported shared library, and Gradle packages it
in the APK. The file is intentionally **not** committed; see
`.github/workflows/build-apk.yml` for the pinned core revision and build steps.

To build locally, run the same `ndk-build` command as CI and copy the output
here before invoking Gradle.
