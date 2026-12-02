# chtui

Interactive all-in-one tui for chmod, chown, chgrp

![chtui demo](demo.gif)

## Install
Those on Fedora (and adjacent) can use my Copr repo to install the compiled binary directly:

```bash
# If you weren't using Copr before
dnf install dnf-plugins-core

dnf copr enable autkuc/unpatched
dnf install chtui
```

## Build

Requires CMake 3.20+, a C++17 compiler, and Git. Depends on FTXUI, fetched by CMake.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

## License

Copyright (C) 2026 Ali Utku Çakır

Licensed under the [GNU General Public License v3.0](LICENSE).
