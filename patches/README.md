# V-Cube 1.0.0 patch

`vcube-1.0.0.patch` contains the changes made to the public V-Cube 1.0.0 source
when building the VCube app used with this boot manager:

1. `project(vcube VERSION 1.0.0)` so the embedded app descriptor reports 1.0.0.
2. `vc_storage.c`: only the explicit `vc_storage_format()` path is allowed to
   format an unmounted card; normal insertion and mount paths still use
   `format_if_mount_failed = false`.

Apply it to a clean checkout of https://github.com/VergiliousWong/vcube-firmware
at its 1.0.0 source revision and build the V-Cube project. Only the resulting
application `.bin` belongs in the firmware library; do not flash V-Cube's
bootloader or its original partition table over this multi-boot layout.

```powershell
git apply --check vcube-1.0.0.patch
git apply vcube-1.0.0.patch
```

The patch is provided for reference and reproducibility. The boot manager and
P4X Lab do not need V-Cube to compile or boot; any compatible ESP32-P4 app that
fits `ota_0` can be installed from the SD library.
