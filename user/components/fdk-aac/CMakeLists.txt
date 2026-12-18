# ==============================================================================
# FDK-AAC 2.0.3 IDF 组件（编码器 + 解码器）
#
# 直接编译 user/third_party/fdk-aac 的源文件，不调用 add_subdirectory：
# IDF 6.1 的组件依赖扫描以 script 模式执行 CMakeLists，add_subdirectory
# 在该模式下不可用。
#
# 编码器：AAC-LC / AAC-ELD（现有 USB→蓝牙路径）。
# 解码器：ADTS/MP4 AAC 解码（媒体播放器本地 SD/文件播放）；
#         libAACdec 依赖 libMpegTPDec、libSBRdec、libSACdec、libDRCdec。
# 编码/解码实例各自使用独立句柄和锁，可同时运行。
# ==============================================================================
set(FDK_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../third_party/fdk-aac")

file(GLOB fdk_srcs
    "${FDK_ROOT}/libAACenc/src/*.cpp"
    "${FDK_ROOT}/libAACdec/src/*.cpp"
    "${FDK_ROOT}/libArithCoding/src/*.cpp"
    "${FDK_ROOT}/libDRCdec/src/*.cpp"
    "${FDK_ROOT}/libFDK/src/*.cpp"
    "${FDK_ROOT}/libMpegTPEnc/src/*.cpp"
    "${FDK_ROOT}/libMpegTPDec/src/*.cpp"
    "${FDK_ROOT}/libPCMutils/src/*.cpp"
    "${FDK_ROOT}/libSBRenc/src/*.cpp"
    "${FDK_ROOT}/libSBRdec/src/*.cpp"
    "${FDK_ROOT}/libSACenc/src/*.cpp"
    "${FDK_ROOT}/libSACdec/src/*.cpp"
    "${FDK_ROOT}/libSYS/src/*.cpp"
)

# Local overrides (kept in this repo so the pinned fdk-aac submodule stays clean):
# - aacdecoder.cpp: move CCE temporaries off stack into heap/WorkBufferCore1
# - genericStds.cpp: add per-core FDK_setPsramAlloc() for decoder allocations
list(REMOVE_ITEM fdk_srcs
    "${FDK_ROOT}/libAACdec/src/aacdecoder.cpp"
    "${FDK_ROOT}/libSYS/src/genericStds.cpp"
)
list(APPEND fdk_srcs
    "${CMAKE_CURRENT_LIST_DIR}/overrides/aacdecoder.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/overrides/genericStds.cpp"
)

idf_component_register(
    SRCS ${fdk_srcs}
    PRIV_REQUIRES freertos heap
    INCLUDE_DIRS
        "${FDK_ROOT}/libAACenc/include"
        "${FDK_ROOT}/libAACdec/include"
        "${FDK_ROOT}/libSYS/include"
    PRIV_INCLUDE_DIRS
        "${FDK_ROOT}/libAACdec/src"
        "${FDK_ROOT}/libArithCoding/include"
        "${FDK_ROOT}/libDRCdec/include"
        "${FDK_ROOT}/libFDK/include"
        "${FDK_ROOT}/libMpegTPEnc/include"
        "${FDK_ROOT}/libMpegTPDec/include"
        "${FDK_ROOT}/libSBRenc/include"
        "${FDK_ROOT}/libSBRdec/include"
        "${FDK_ROOT}/libSACenc/include"
        "${FDK_ROOT}/libSACdec/include"
        "${FDK_ROOT}/libPCMutils/include"
)

# FDK 是 C++98 代码；用 gnu++11 编译，关闭异常/RTTI。-O2 优先实时性/I-cache。
target_compile_options(${COMPONENT_LIB} PRIVATE
    -std=gnu++11
    -O2
    -ffunction-sections
    -fdata-sections
    -fno-exceptions
    -fno-rtti
    -Wno-error
)
