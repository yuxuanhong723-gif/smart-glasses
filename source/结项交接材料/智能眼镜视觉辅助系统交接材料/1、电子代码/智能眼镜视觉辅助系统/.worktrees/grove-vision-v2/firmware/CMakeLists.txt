cmake_minimum_required(VERSION 3.16)

# Components are managed by the IDF Component Manager.
# Use idf_component.yml in main/ to declare dependencies.
# EXTRA_COMPONENT_DIRS is not used — the component manager resolves
# dependencies and populates managed_components/ automatically.

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esp32_yolo_glasses)
