set(DR_LIBS_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../third_party/dr_libs")
idf_component_register(
    SRCS "dr_libs_impl.c"
    INCLUDE_DIRS "${DR_LIBS_ROOT}"
    PRIV_REQUIRES heap
)
# dr_libs is third-party C; suppress its warnings locally.
# -O3 主要给 192k/24 FLAC 解码热路径；播放顺序读取，不需要 CRC/二分 seek。
target_compile_options(${COMPONENT_LIB} PRIVATE
    -O3
    -Wno-error
    -Wno-logical-op
    -Wno-unused-function
    -Wno-unused-variable
    -Wno-unused-parameter
    -Wno-type-limits
)
target_compile_definitions(${COMPONENT_LIB} PUBLIC
    DR_FLAC_NO_OGG
    DR_FLAC_NO_WCHAR
    DR_FLAC_NO_SIMD
    DR_FLAC_NO_CRC
    DR_MP3_NO_SIMD
    DR_MP3_FLOAT_OUTPUT
    DR_MP3_DATA_CHUNK_SIZE=16384
    DR_WAV_NO_WCHAR
)
