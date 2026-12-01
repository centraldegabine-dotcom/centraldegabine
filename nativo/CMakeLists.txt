cmake_minimum_required(VERSION 3.20)
project(CentralATS LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# runtime estático: o jogador não precisa instalar o Visual C++ Redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_options(/utf-8 /W3 /permissive-)
add_compile_definitions(UNICODE _UNICODE NOMINMAX)

# os cabeçalhos da SCS usam "../common/..."; copiados para a pasta de build para não estourar
# o limite de 260 caracteres do Windows quando o projeto está numa pasta funda
file(COPY ${CMAKE_SOURCE_DIR}/deps/scs_sdk/include/ DESTINATION ${CMAKE_BINARY_DIR}/scs_sdk)
set(SCS_SDK ${CMAKE_BINARY_DIR}/scs_sdk)
file(COPY ${CMAKE_SOURCE_DIR}/deps/webview2/build/native/include/ DESTINATION ${CMAKE_BINARY_DIR}/webview2/include)
file(COPY ${CMAKE_SOURCE_DIR}/deps/webview2/build/native/x64/WebView2LoaderStatic.lib DESTINATION ${CMAKE_BINARY_DIR}/webview2/x64)
set(WEBVIEW2 ${CMAKE_BINARY_DIR}/webview2)

# ---------- Plugin do jogo (DLL) ----------
add_library(central_ats_plugin SHARED
  plugin/central_ats_plugin.cpp
  plugin/central_ats_plugin.def)
target_include_directories(central_ats_plugin PRIVATE ${SCS_SDK} shared)

# ---------- Tela da cabine (DLL, EXPERIMENTAL) ----------
add_library(central_ats_screen SHARED
  screen/central_ats_screen.cpp
  screen/central_ats_screen.def)
target_include_directories(central_ats_screen PRIVATE ${SCS_SDK} shared)
target_link_libraries(central_ats_screen PRIVATE d3d11 dxgi dinput8 dxguid)

# ---------- App (EXE) ----------
add_executable(CentralATS WIN32
  app/main.cpp
  app/telemetry_reader.cpp
  app/media_session.cpp
  app/cabin_screen.cpp
  app/screencast.cpp
  app/audio_duck.cpp
  app/radios.cpp
  app/android_auto.cpp
  app/voice_command.cpp
  app/lan_server.cpp
  app/game_setup.cpp
  app/map_lock.cpp
  app/node_download.cpp
  app/update_check.cpp
  app/central_ats.rc)  # ícone e versão (o ícone sai do app/gerar_icone_app.ps1)
target_include_directories(CentralATS PRIVATE ${WEBVIEW2}/include shared app)
target_link_libraries(CentralATS PRIVATE
  ${WEBVIEW2}/x64/WebView2LoaderStatic.lib
  windowsapp shlwapi dwmapi version windowscodecs ws2_32 winmm urlmon)

# copia a interface (HTML/CSS/JS) para o lado do EXE
add_custom_command(TARGET CentralATS POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/../public $<TARGET_FILE_DIR:CentralATS>/ui)

# ---------- Teste do plugin sem o jogo ----------
add_executable(plugin_test tests/plugin_test.cpp app/telemetry_reader.cpp)
target_include_directories(plugin_test PRIVATE ${SCS_SDK} shared app)

add_executable(screen_test tests/screen_test.cpp)
target_include_directories(screen_test PRIVATE ${SCS_SDK} shared)
target_link_libraries(screen_test PRIVATE d3d11 dxgi)

# lógica da tela da cabine sem o jogo (qual linha do .ini vale, avisos, auto-orientação)
add_executable(screen_logic_test tests/screen_logic_test.cpp)
target_include_directories(screen_logic_test PRIVATE screen)
# auto-orientação de ponta a ponta: "jogo" falso que mostra a tela virada na imagem final
add_executable(orient_test tests/orient_test.cpp)
target_include_directories(orient_test PRIVATE ${SCS_SDK} shared)
target_link_libraries(orient_test PRIVATE d3d11 dxgi)
add_executable(lan_test tests/lan_test.cpp app/lan_server.cpp)
add_executable(setup_test tests/setup_test.cpp app/game_setup.cpp)
target_include_directories(setup_test PRIVATE app)
target_link_libraries(setup_test PRIVATE shell32 ole32 advapi32 version)

# comparação de versões do aviso de atualização (sem rede)
add_executable(update_test tests/update_test.cpp app/update_check.cpp)
target_include_directories(update_test PRIVATE app)
target_link_libraries(update_test PRIVATE urlmon)
add_executable(maplock_test tests/maplock_test.cpp app/map_lock.cpp app/node_download.cpp)
target_include_directories(maplock_test PRIVATE app ${WEBVIEW2}/include)
target_link_libraries(maplock_test PRIVATE shell32 shlwapi ole32 advapi32)
target_include_directories(lan_test PRIVATE app)
target_link_libraries(lan_test PRIVATE ws2_32)

add_executable(overlay_test tests/overlay_test.cpp)
target_include_directories(overlay_test PRIVATE ${SCS_SDK} shared)
target_link_libraries(overlay_test PRIVATE d3d11 dxgi)

# teste do "mapa do jogo" (a DLL manda o mapa do GPS para a Central)
add_executable(gmap_test tests/gmap_test.cpp)
target_include_directories(gmap_test PRIVATE ${SCS_SDK} shared)
target_link_libraries(gmap_test PRIVATE d3d11 dxgi)
