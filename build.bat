@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /std:c++17 /EHsc /O2 /I"external\include" /D GLFW_DLL /Fe:F1Racer.exe external\src\glad.c main.cpp /link /LIBPATH:external\lib glfw3.lib opengl32.lib
