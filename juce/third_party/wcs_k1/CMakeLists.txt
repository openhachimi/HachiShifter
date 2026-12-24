add_library(hachi_wcs_k1 STATIC
    wcs_k1.cpp
    dsp/controls.c
    dsp/llsm-layer0.c
    dsp/llsm-layer1.c
    dsp/envelope.c
    dsp/math-funcs.c
)
target_include_directories(hachi_wcs_k1 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(hachi_wcs_k1 PRIVATE ciglet)
target_compile_features(hachi_wcs_k1 PRIVATE cxx_std_17 c_std_11)
target_compile_definitions(hachi_wcs_k1 PRIVATE FP_TYPE=float _USE_MATH_DEFINES)
if(MSVC)
    target_compile_options(hachi_wcs_k1 PRIVATE /utf-8 $<$<COMPILE_LANGUAGE:CXX>:/EHsc>)
endif()
