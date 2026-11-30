# Contributing

Use the [documentation index](docs/DOCUMENTATION.md) to find the relevant design notes.
Implement portable behavior in Rust. For C ABI changes, update the Rust types, the
headers under `driver/`, and the host ABI layout tests together.

Run the host suite from the repository root:

```sh
cmake -S driver/tests -B driver/tests/build_ci -G Ninja
cmake --build driver/tests/build_ci --parallel
ctest --test-dir driver/tests/build_ci --output-on-failure
```

On Windows, `tools/d991.ps1 preflight` also verifies the firmware build, reserved
Flash sectors, and memory budget. See the [build guide](README.md).
