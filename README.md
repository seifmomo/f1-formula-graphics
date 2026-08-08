# F1 Formula Graphics

A 3D Formula 1 racing game built with OpenGL, GLFW, GLAD and GLM. Drive a low-poly F1 car around a track with a chase camera.

## Build

Requires Visual Studio 2022 Build Tools (MSVC).

```bat
build.bat
```

Run `F1Racer.exe` afterwards.

## Controls

- `W` / `S` — accelerate / brake
- `A` / `D` — steer
- Mouse — look around
- `Esc` — exit

## Files

- `main.cpp` — game logic and rendering
- `Camera.h` — camera controller
- `external/` — GLFW, GLAD, GLM dependencies
- `build.bat` — MSVC build script

## Dependencies

- OpenGL 3.3+
- GLFW3, GLAD, GLM (vendored in `external/`)
