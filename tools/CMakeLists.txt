set(ADT_WAV "${audiodsptools_SOURCE_DIR}/dsp/wav.cpp")

foreach(tool ampsurd_render ampsurd_bench)
  add_executable(${tool} ${tool}.cpp ${ADT_WAV})
  target_include_directories(${tool} PRIVATE "${audiodsptools_SOURCE_DIR}/dsp" "${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(${tool} PRIVATE ampsurd_core)
  if(NOT MSVC)
    find_package(Threads REQUIRED)
    target_link_libraries(${tool} PRIVATE Threads::Threads)
  endif()
endforeach()

add_executable(limiter_test limiter_test.cpp)
target_link_libraries(limiter_test PRIVATE ampsurd_core)

add_executable(engine_test engine_test.cpp)
target_link_libraries(engine_test PRIVATE ampsurd_core)

add_executable(mix_experiment mix_experiment.cpp)
target_link_libraries(mix_experiment PRIVATE ampsurd_core)

add_executable(gate_tuner_test gate_tuner_test.cpp)
target_link_libraries(gate_tuner_test PRIVATE ampsurd_core)

add_executable(frankenstein_test frankenstein_test.cpp)
target_link_libraries(frankenstein_test PRIVATE ampsurd_core)

add_executable(ir_test ir_test.cpp)
target_link_libraries(ir_test PRIVATE ampsurd_core)

add_executable(fx_test fx_test.cpp)
target_link_libraries(fx_test PRIVATE ampsurd_core)

add_executable(pitch_test pitch_test.cpp)
target_link_libraries(pitch_test PRIVATE ampsurd_core)

add_executable(root_test root_test.cpp)
target_link_libraries(root_test PRIVATE ampsurd_core)

add_executable(blend_spectrum blend_spectrum.cpp)
target_link_libraries(blend_spectrum PRIVATE ampsurd_core)

add_executable(doubler_test doubler_test.cpp)
target_link_libraries(doubler_test PRIVATE ampsurd_core)

add_executable(enhance_test enhance_test.cpp)
target_link_libraries(enhance_test PRIVATE ampsurd_core)

add_executable(cab_ir_test cab_ir_test.cpp ${ADT_WAV})
target_include_directories(cab_ir_test PRIVATE "${audiodsptools_SOURCE_DIR}/dsp" "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(cab_ir_test PRIVATE AMPSURD_SOURCE_DIR="${PROJECT_SOURCE_DIR}" _USE_MATH_DEFINES)
target_link_libraries(cab_ir_test PRIVATE ampsurd_core)

add_executable(amp_profile_test amp_profile_test.cpp ${ADT_WAV})
target_include_directories(amp_profile_test PRIVATE "${audiodsptools_SOURCE_DIR}/dsp" "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(amp_profile_test PRIVATE AMPSURD_SOURCE_DIR="${PROJECT_SOURCE_DIR}" _USE_MATH_DEFINES)
target_link_libraries(amp_profile_test PRIVATE ampsurd_core)

add_executable(match_test match_test.cpp)
target_link_libraries(match_test PRIVATE ampsurd_core)

add_executable(lowend_test lowend_test.cpp)
target_link_libraries(lowend_test PRIVATE ampsurd_core)
