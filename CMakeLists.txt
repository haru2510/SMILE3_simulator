cmake_minimum_required(VERSION 3.16)
project(gdml_test)

find_package(Geant4 REQUIRED)
include(${Geant4_USE_FILE})

find_package(ROOT REQUIRED COMPONENTS RIO Tree Hist)


add_executable(gdml_test src/gdml_test.cc)
target_link_libraries(gdml_test ${Geant4_LIBRARIES} ROOT::RIO ROOT::Tree ROOT::Hist)

add_executable(gdml_test_view src/gdml_test_view.cc)
target_link_libraries(gdml_test_view ${Geant4_LIBRARIES})

add_executable(geom_test src/geom_test.cc)
target_link_libraries(geom_test ${Geant4_LIBRARIES})

add_executable(geom_navtest src/geom_navtest.cc)
target_link_libraries(geom_navtest ${Geant4_LIBRARIES})

add_executable(list_nist_materials src/list_nist_materials.cc)
target_link_libraries(list_nist_materials ${Geant4_LIBRARIES})

add_executable(point_locate src/point_locate.cc)
target_link_libraries(point_locate ${Geant4_LIBRARIES})

add_executable(track_probe src/track_probe.cc)
target_link_libraries(track_probe ${Geant4_LIBRARIES})

add_executable(find_pos src/find_pos.cc)
target_link_libraries(find_pos ${Geant4_LIBRARIES})

add_executable(sphere_navtest src/sphere_navtest.cc)
target_link_libraries(sphere_navtest ${Geant4_LIBRARIES})

add_executable(xsec_check src/xsec_check.cc)
target_link_libraries(xsec_check ${Geant4_LIBRARIES})
