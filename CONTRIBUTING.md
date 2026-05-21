# Contributing

Thanks for helping improve LIT.

## Development Setup

```sh
git submodule update --init --recursive
CCACHE_DISABLE=1 cmake -S . -B build -G Ninja
CCACHE_DISABLE=1 cmake --build build
CCACHE_DISABLE=1 ctest --test-dir build --output-on-failure
```

## Code Style

- Use C++23.
- Keep collectors and platform-specific code under `src/platform/linux`.
- Keep UI-only state and rendering code under `src/gui`.
- Prefer small, explicit data structures over hidden global state.
- Keep privileged actions behind confirmation flows in the GUI.
- Keep user-visible strings plain and direct.

## Pull Requests

- Include focused changes.
- Add or update tests for parsers, action wrappers, or stateful behavior.
- Run `git diff --check` before opening a pull request.
- Do not commit build directories, package artifacts, local config files, or
  temporary disk test files.

## Dependencies

Dear ImGui and ImPlot are tracked as Git submodules under `third_party/`. Avoid
vendoring additional libraries unless the dependency is small, stable, and hard
to obtain through distro packages.
