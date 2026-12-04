# Universal NTFS Library
Designed to be shared between usermode and kernelmode applications, this library provides everything you need to work with NTFS formatted filesystems.

## Targets
To facilitate sharing between different environments, you need to link an environment specific library in addition to the portable NTFS lib. A list of libraries is provided below.

- `untfslib`: A portable NTFS library
- `untfslib_km`: Extensions to use `untfslib`in Kernelmode.
- `untfslib_um`: Extensions to use `untfslib` in Usermode.
- `untfslib_fl`: Extensions to use `untfslib` in FreeLdr code.
