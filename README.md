# 3D Model Interactive Slicer (MPU + ToF + VTK)

A C++ application built with the **Visualization Toolkit (VTK) and Qt6** that reads real-time orientation (MPU) and distance (Time-of-Flight) sensor data over a serial port to dynamically slice multiples 3D mesh, allowing users to inspect the interior of multiple 3D models in real time.

## Features

- **Real-Time Serial Communication:** Reads incoming sensor data at `115200` baud using `serialib` (cross-platform support for Windows and Linux/macOS).
- **Dynamic 3D Clipping Plane:** Converts roll, pitch, and yaw angles into a 3D normal vector and adjusts the plane's elevation using ToF distance measurements.
- **Tilt-Compensated Height & Smoothing:** Applies cosine tilt compensation and an exponential moving average filter to keep the clipping plane smooth and stable.
- **Textured 3D Rendering:** Loads `.obj` models with `.png` textures and provides interactive camera controls (`TrackballCamera`) alongside a 3D orientation axes widget.

## Hardware & Serial Data Format

To use this application, connect a microcontroller (e.g., Arduino, ESP32, STM32) wired to an **MPU (IMU)** and a **ToF distance sensor**. 

The microcontroller must transmit comma-separated values terminated by a newline (`\n`) at **115200 baud**:

```text
roll,pitch,yaw,distance\n
```

- **`roll`, `pitch`, `yaw`:** Orientation angles in **degrees**.
- **`distance`:** Distance reading from the ToF sensor in **millimeters** (values `> 600` or `-1` are treated as `0`).

**Example payload:**
```text
12.5,-4.2,0.0,145.0
```

## Prerequisites
- **Qt6 Creator** (Qt 6.12 or later)
- **C++ Compiler** (C++11 or later)
- **VTK (Visualization Toolkit)** (version 8.x or 9.x)
- **CMake** (recommended for building VTK projects)
- **`serialib`** library (included in `serial_input/serialib.h`) (https://github.com/imabot2/serialib)
  
## Setup & Usage


Use Qt Creator and import the project with **CMakeLists.txt** file.
Build the project in Qt Creator

**Linux** (Tested in Fedora 45, KDE Plasma, Wayland Compositor)
  ```text
  sudo dnf install vtk-devel vtk-qt
  ```
  and also install Qt

**Prepare 3D Assets:**
   Ensure your `.obj` model and `.png` texture files have the same name (object.obj and object.png) and are placed in the working directory where the executable runs .


## Controls
- **Choose connecting USB port**: choose the connecting USB of the Microcontroller and press "Connect".
- **Press Reset Clipping Plane**.
- **Import 3D assets**: Select the .obj file, software will auto choose the .png file that has same name as texture for the model.
- **Left Click + Drag:** Rotate the 3D camera around the model.
- **Right Click + Drag / Scroll Wheel:** Zoom in and out to inspect the clipped interior.
- **Middle Click + Drag:** Pan the camera.
- **Physical Sensor Movement:** Tilt and move the sensor closer/farther to control the angle and depth of the cross-section cut.
