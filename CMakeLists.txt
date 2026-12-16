cmake_minimum_required(VERSION 3.16)
project(cardmesh CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(CURL REQUIRED)
find_package(SQLite3 REQUIRED)

add_library(nlohmann_json INTERFACE)
target_include_directories(nlohmann_json INTERFACE ${CMAKE_SOURCE_DIR}/third_party)

add_library(cardmesh_core STATIC
    src/api/HttpClient.cpp
    src/api/MeshMonitorClient.cpp
    src/hardware/HardwareStatus.cpp
    src/mesh/Aes.cpp
    src/mesh/LoraRegions.cpp
    src/mesh/MeshCoreCrypto.cpp
    src/mesh/MeshCorePacketCodec.cpp
    src/mesh/MeshPacketCodec.cpp
    src/mesh/MeshtasticCrypto.cpp
    src/mesh/Protobuf.cpp
    src/mesh/ModemPresets.cpp
    src/mesh/DeviceRole.cpp
    src/mesh/Sha256.cpp
    src/mesh/Sha512.cpp
    src/mesh/Ed25519.cpp
    src/storage/Settings.cpp
    src/storage/SettingsCli.cpp
    src/storage/Database.cpp
    src/update/UpdateChecker.cpp
    src/update/UpdateInstaller.cpp
    src/update/UpdateWorker.cpp
)

target_include_directories(cardmesh_core PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(cardmesh_core PUBLIC CURL::libcurl SQLite3::SQLite3 nlohmann_json)

add_executable(cardmesh src/main.cpp)
target_link_libraries(cardmesh PRIVATE cardmesh_core)

enable_testing()
add_subdirectory(tests)
