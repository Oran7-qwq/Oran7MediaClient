add_executable(ui_resume_checks main.cpp
    "${ORAN7_SOURCE_ROOT}/src/cpp/QtQuicCppExtend/Oran7PointerParallax.cpp"
    "${ORAN7_SOURCE_ROOT}/src/cpp/QtQuicCppExtend/Oran7PointerParallax.h")
target_include_directories(ui_resume_checks PRIVATE "${ORAN7_SOURCE_ROOT}/src/cpp/QtQuicCppExtend")
target_compile_definitions(ui_resume_checks PRIVATE APP_ROOT="${ORAN7_SOURCE_ROOT}")
target_link_libraries(ui_resume_checks PRIVATE Qt6::Quick Qt6::Qml Qt6::Test)

add_executable(display_color_query_checks display-query.cpp
    "${ORAN7_SOURCE_ROOT}/src/cpp/Oran7VideoGPURender/Oran7DisplayColorQuery.cpp"
    "${ORAN7_SOURCE_ROOT}/src/cpp/Oran7VideoGPURender/Oran7DisplayColorQuery.h")
target_include_directories(display_color_query_checks PRIVATE
    "${ORAN7_SOURCE_ROOT}/src/cpp/Oran7VideoGPURender"
    "${ORAN7_SOURCE_ROOT}/src/cpp/GlobalSingleton")
target_link_libraries(display_color_query_checks PRIVATE Oran7Core Qt6::Test)
