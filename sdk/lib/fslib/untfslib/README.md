# Universal NTFS Library
Designed to be shared between user mode, kernel mode, and FreeLdr; this library provides everything you need to work with NTFS formatted filesystems.

## Targets
To facilitate sharing between different environments, you need to link an environment specific library in addition to untfslib. A list of libraries is provided below.

- `untfslib`: The universal NTFS library
- `untfslib_km`: Extensions to use `untfslib` in kernel mode.
- `untfslib_um`: Extensions to use `untfslib` in user mode.
- `untfslib_fl`: Extensions to use `untfslib` in FreeLdr.
