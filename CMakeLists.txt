cmake_minimum_required(VERSION 3.16)
project(chat LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Network)

# 伺服器執行檔
add_executable(chat_server WIN32
    protocol.h
    server.h
    server.cpp
)
set_target_properties(chat_server PROPERTIES WIN32_EXECUTABLE TRUE)
target_include_directories(chat_server PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(chat_server PRIVATE Qt6::Widgets Qt6::Network)
if(MINGW)
    target_link_options(chat_server PRIVATE -mwindows)
endif()

# 客戶端執行檔
add_executable(chat_client WIN32
    protocol.h
    client_core.h
    client_core.cpp
    client_ui.h
    client_ui.cpp
)
set_target_properties(chat_client PROPERTIES WIN32_EXECUTABLE TRUE)
target_include_directories(chat_client PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(chat_client PRIVATE Qt6::Widgets Qt6::Network)
if(MINGW)
    target_link_options(chat_client PRIVATE -mwindows)
endif()
