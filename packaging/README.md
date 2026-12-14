# Local CatgirlEngine packages

Run these commands from the independent CatgirlsEngine checkout in the
Catgirls Workspace. The build uses Python 3, CMake and Visual Studio with the
Desktop development with C++ workload. The default generator is Visual Studio
18 2026. Use the SDK script's `--help` for tool or generator overrides.

```powershell
py -3 -B packaging/package_catalog.py
py -3 -B packaging/package_sdk.py
```

The commands use local inputs and tools. Run the catalog command when the
pinned 2.5.2 data package needs to be generated. The SDK packager reads that
package and verifies the preserved 0.1.0.5 candidate under `build/capacity1024/sdk-candidate`.

## Product name

Up to 0.1.0.5 the product was published as CatgirlGraphEngine. Version 0.2.0.0
renames the DLL, import library, header directory, CMake package and manifest
`product` to CatgirlEngine. The C ABI, its `cge_` and `CGE_` prefixes, ABI
version 1 and the manifest schema `catgirl.graph-engine-sdk/1` are unchanged.

## SDK 0.2.0.0 candidate

The packager records a byte-for-byte copy of the build inputs in each run's
`sources/` directory. The associated `sources.json` lists each input SHA-256 and
the overall source identity. The packager builds and installs x64 Release twice below
`CatgirlsEngine/build/rename0200/`. It uses the Engine's CMake
install rules and a statically linked MSVC runtime. It compares every
file from the two installs, checks the DLL's machine type and Windows imports,
and compares its export table and public ABI constants with 0.1.0.5.

To stage the Release binary from the integration test build, configure and
build under `build/rename0200/engine`, then run the command below. This
reuses the DLL and runs a separate package smoke. The validation report
identifies the staged build.

```powershell
py -3 -B packaging/package_sdk.py --stage-build build/rename0200/engine
```

The console consumer in `packaging/smoke` builds from a relocated SDK copy.
It verifies the app-local DLL, the product version, ABI 1, the packaged
catalog's identity and graph counts, and successful responses from scene
operations 5–13, including [weighted selection](../docs/weighted-selection.md)
and the [connection browse and edit contract](../docs/calibrated-connections.md).
The package includes the shared selfie fixture under `share/doc/CatgirlEngine/fixtures/`.
The responses are saved in `consumer/dispatch.json`. Its
runtime PATH contains only the Windows system directories.

The validated candidate is at `CatgirlsEngine/build/rename0200/sdk-candidate/`.
Each build retains a `validation.json` report in its own directory.
The packager archives a superseded candidate in the new build's directory.
A successful build
contains the public header under `include/`, `bin/CatgirlEngine.dll`,
`lib/CatgirlEngine.lib`, relocatable CMake package files and licensing
materials under `share/licenses/CatgirlEngine/`.

Point `CMAKE_PREFIX_PATH` to the package root and configure a Windows x64
consumer using the Release configuration.

```cmake
find_package(CatgirlEngine 0.2.0.0 EXACT CONFIG REQUIRED)
target_link_libraries(my_consumer PRIVATE CatgirlEngine::CatgirlEngine)

add_custom_command(TARGET my_consumer POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "$<TARGET_FILE:CatgirlEngine::CatgirlEngine>"
        "$<TARGET_FILE_DIR:my_consumer>"
    VERBATIM)
```

Use `<CatgirlEngine/CatgirlEngine.h>` in native code. Consumers
that load the C ABI directly can deploy the DLL alongside their executable.

The packager writes `manifest.json` after validation. The manifest identifies
the product, version, ABI, platform, configuration, runtime imports and exports,
and SHA-256 of each install file. `sdkId` is the SHA-256 of the UTF-8
JSON manifest with sorted keys, compact separators and the `sdkId` member omitted.

## Final SDK installation

Promote the approved candidate only after the coordinator confirms that the
Engine core is ready. Use the SDK ID from that candidate's manifest.

```powershell
py -3 -B packaging/package_sdk.py --promote '<approved SDK ID>'
```

Promotion verifies the approved identity and every file hash, runs the isolated
consumer again, and installs those exact bytes at
`SDKs/CatgirlEngine/0.2.0.0/`. An identical previously installed package
can be confirmed by rerunning the command. A different installation at the
same version stays in place and the command reports the mismatch. The earlier
`SDKs/CatgirlGraphEngine/0.1.0.0/`, `SDKs/CatgirlGraphEngine/0.1.0.1/` and
`SDKs/CatgirlGraphEngine/0.1.0.2/` packages keep their original names.

## Catalog 2.5.2

The independent data root is `SDKs/CatgirlEngine/catalogs/2.5.2/`, a byte-identical
copy of `SDKs/CatgirlGraphEngine/catalogs/2.5.2/`.
Load `manifest.json`, `graph.json` and `scene25.json` as exact bytes with
`cge_v1_catalog_open`. Applications can stage those three files together in
their own data directory. The Explorer map under
`explorer/mapa_macros_grafo.json` is available for the visualizer.

The catalog script snapshots the byte-matched Studio and Calibrator source
documents and the Calibrator's base graph, layout continuity, map and Python
generator. The checkouts are `CatgirlsStudio` and `CatgirlsCalibrator`, which hold
the former 2.5 worktrees' work. It runs the existing Calibrator
generator on that snapshot and checks the four source digests, the generated
graph digest and the catalog reference. The catalog includes 105 prefabs,
7,387 vertices, 13,266 edges and 93 dimensions.

| Identity | Value |
| --- | --- |
| Catalog reference | `sha256:a910cbc66238b0e4b7bda8e8320a3f7bd7a78934edbba78e98dc6f7d50b44d1c` |
| Graph SHA-256 | `f78e0f5957de25d7d0e1db4fe3afce15b13a9954b5dc0b50c0d81b76e06ca614` |
