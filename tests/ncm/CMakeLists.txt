cmake_minimum_required(VERSION 3.16)
project(NcmChecks LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 REQUIRED COMPONENTS Core Network WebSockets Test)
set(ROOT "${ORAN7_SOURCE_ROOT}")
set(API "${ROOT}/src/ncm/api")
set(SESSION "${ROOT}/src/ncm/session")
set(NETWORK "${ROOT}/src/ncm/network")
add_executable(ncm_checks main.cpp "${API}/Oran7NcmJsonMapper.cpp" "${API}/NcmAsyncHandlers.cpp"
 "${API}/NcmSongApi.cpp" "${API}/NcmPlaylistApi.cpp" "${API}/NcmUserApi.cpp"
 "${NETWORK}/CurlHttpClient.h" "${NETWORK}/CookieStore.cpp"
 "${SESSION}/NcmSession.cpp" "${SESSION}/WebLoginController.cpp")
target_include_directories(ncm_checks PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${API}"
 "${SESSION}" "${NETWORK}" "${ROOT}/src/ncm/protocol" "${ROOT}/src/cpp/GlobalSingleton")
target_link_libraries(ncm_checks PRIVATE Oran7Core Qt6::Core Qt6::Network Qt6::WebSockets Qt6::Test)
