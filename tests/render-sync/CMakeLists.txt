set(RENDER "${ORAN7_SOURCE_ROOT}/src/cpp/Oran7VideoGPURender")
add_executable(device_sharing_checks device-sharing.cpp "${RENDER}/Oran7D3D11DeviceSharing.cpp")
target_include_directories(device_sharing_checks PRIVATE "${RENDER}")
target_link_libraries(device_sharing_checks PRIVATE Qt6::Quick Qt6::GuiPrivate d3d11 dxgi)
add_executable(device_swapchain_checks device-sharing.cpp "${RENDER}/Oran7D3D11DeviceSharing.cpp")
target_compile_definitions(device_swapchain_checks PRIVATE ORAN7_NATIVE_SWAPCHAIN=1)
target_include_directories(device_swapchain_checks PRIVATE "${RENDER}")
target_link_libraries(device_swapchain_checks PRIVATE Qt6::Quick Qt6::GuiPrivate d3d11 dxgi)
add_executable(render_sync_checks main.cpp "${RENDER}/D3d11Videoitem.cpp" "${RENDER}/D3d11Videoitem.h"
    "${RENDER}/D3d11VideoRenderNode.cpp" "${RENDER}/D3d11DeviceProvider.cpp" "${RENDER}/D3d11DeviceProvider.h"
    "${RENDER}/Oran7VideoColorSpace.cpp" "${RENDER}/Oran7HdrCompositor.cpp"
    "${RENDER}/Oran7HdrWindowOutput.cpp" "${RENDER}/Oran7HdrWindowOutput.h"
    "${RENDER}/Oran7DisplayColorQuery.cpp" "${RENDER}/Oran7DisplayColorQuery.h")
target_include_directories(render_sync_checks PRIVATE "${RENDER}" "${FFMPEG_ROOT_DIR}/include")
target_link_libraries(render_sync_checks PRIVATE Oran7Core Qt6::Quick Qt6::QuickPrivate Qt6::GuiPrivate Qt6::Test
    "${FFMPEG_ROOT_DIR}/lib/avutil.lib" "${FFMPEG_ROOT_DIR}/lib/swscale.lib" d3d11 dxgi)
qt_add_shaders(render_sync_checks "render_sync_shaders" PREFIX "/" BASE "${ORAN7_SOURCE_ROOT}"
    FILES "${ORAN7_SOURCE_ROOT}/shaders/video.vert" "${ORAN7_SOURCE_ROOT}/shaders/video.frag"
        "${ORAN7_SOURCE_ROOT}/shaders/hdrComposite.vert" "${ORAN7_SOURCE_ROOT}/shaders/hdrComposite.frag")

add_executable(hdr_video_checks hdr.cpp "${RENDER}/D3d11Videoitem.cpp" "${RENDER}/D3d11Videoitem.h"
    "${RENDER}/D3d11VideoRenderNode.cpp" "${RENDER}/D3d11DeviceProvider.cpp" "${RENDER}/D3d11DeviceProvider.h"
    "${RENDER}/Oran7VideoColorSpace.cpp" "${RENDER}/Oran7HdrCompositor.cpp"
    "${RENDER}/Oran7HdrWindowOutput.cpp" "${RENDER}/Oran7HdrWindowOutput.h"
    "${RENDER}/Oran7DisplayColorQuery.cpp" "${RENDER}/Oran7DisplayColorQuery.h")
target_include_directories(hdr_video_checks PRIVATE "${RENDER}" "${FFMPEG_ROOT_DIR}/include")
target_link_libraries(hdr_video_checks PRIVATE Oran7Core Qt6::Quick Qt6::GuiPrivate Qt6::Test
    "${FFMPEG_ROOT_DIR}/lib/avutil.lib" "${FFMPEG_ROOT_DIR}/lib/swscale.lib" d3d11 dxgi)
qt_add_shaders(hdr_video_checks "hdr_video_shaders" PREFIX "/" BASE "${ORAN7_SOURCE_ROOT}"
    FILES "${ORAN7_SOURCE_ROOT}/shaders/video.vert" "${ORAN7_SOURCE_ROOT}/shaders/video.frag"
        "${ORAN7_SOURCE_ROOT}/shaders/hdrComposite.vert" "${ORAN7_SOURCE_ROOT}/shaders/hdrComposite.frag")
