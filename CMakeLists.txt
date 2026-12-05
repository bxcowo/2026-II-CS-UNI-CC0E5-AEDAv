cmake_minimum_required(VERSION 3.20)
project(AEDAv LANGUAGES C CXX)  # C: lo necesita FindMPI (dependencia de VTK en Debian)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(AED_WITH_VTK "Compilar el visor VTK de los arboles (si se encuentra VTK 9)" ON)
option(AED_TSAN     "Compilar con ThreadSanitizer para revisar la concurrencia"   OFF)

add_executable(main main.cpp Demos.cpp)
target_include_directories(main PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(main PRIVATE -Wall -Wextra)

find_package(Threads REQUIRED)
target_link_libraries(main PRIVATE Threads::Threads)

if (AED_TSAN)
    target_compile_options(main PRIVATE -fsanitize=thread -g -O1)
    target_link_options(main PRIVATE -fsanitize=thread)
endif()

if (AED_WITH_VTK)
    # El paquete de VTK de Debian/Ubuntu enlaza VTK::mpi contra MPI::MPI_C:
    # hay que buscar MPI antes para que ese target exista.
    find_package(MPI QUIET COMPONENTS C)
    find_package(VTK 9 QUIET COMPONENTS
        CommonCore
        CommonDataModel
        CommonColor
        FiltersCore
        FiltersSources
        RenderingCore
        RenderingOpenGL2
        RenderingFreeType
        RenderingContextOpenGL2
        RenderingLabel
        InteractionStyle
        ViewsInfovis
        InfovisLayout
        IOImage)

    if (VTK_FOUND)
        message(STATUS "VTK ${VTK_VERSION} encontrado: visor activado")
        target_compile_definitions(main PRIVATE AED_WITH_VTK)
        target_link_libraries(main PRIVATE ${VTK_LIBRARIES})
        vtk_module_autoinit(TARGETS main MODULES ${VTK_LIBRARIES})
    else()
        message(WARNING "VTK 9 no encontrado: se compila sin el visor")
    endif()
endif()

find_package(Doxygen OPTIONAL_COMPONENTS dot)
if (DOXYGEN_FOUND)
    add_custom_target(docs
        COMMAND ${DOXYGEN_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/Doxyfile
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        COMMENT "Generando la documentacion con Doxygen en docs/html"
        VERBATIM)
endif()
