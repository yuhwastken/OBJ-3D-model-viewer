cmake_minimum_required(VERSION 3.16)
project(QtVtkSlicer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets OpenGLWidgets)
find_package(VTK REQUIRED COMPONENTS
  CommonCore
  CommonDataModel
  FiltersCore
  IOGeometry
  IOImage
  InteractionStyle
  InteractionWidgets
  RenderingAnnotation
  RenderingCore
  RenderingOpenGL2
  GUISupportQt
)

qt_standard_project_setup()

qt_add_executable(QtVtkSlicer
  main.cpp
  serial_input/serialib.cpp
)

target_link_libraries(QtVtkSlicer PRIVATE
  Qt6::Widgets
  Qt6::OpenGLWidgets
  ${VTK_LIBRARIES}
)

vtk_module_autoinit(
  TARGETS QtVtkSlicer
  MODULES ${VTK_LIBRARIES}
)