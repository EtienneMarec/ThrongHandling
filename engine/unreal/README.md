# The same crowd in Unreal's Mass Entity

The world of steps 1 to 4, stored and updated by Mass Entity instead of this project's own arrays. The arithmetic is the one of the repository
(`src/sim/common/steering.h` is included as it is), so the state is the same bit for bit. Nothing in this folder is copied from the engine.

Needs Unreal Engine 5.8 and Visual Studio 2022. From the root of the repository, with `UE` the folder of the engine:

```
"%UE%\Engine\Build\BatchFiles\Build.bat" ThrongMass Win64 Shipping "%CD%\engine\unreal\ThrongMass.uproject"
python tools/run_all.py --steps c3,c3c
```

It is a program that measures, not a game: with `-throng` it runs before the engine opens a window or loads a map, writes its files and exits.
The options are at the top of `Source/ThrongMass/ThrongMass.cpp`.
