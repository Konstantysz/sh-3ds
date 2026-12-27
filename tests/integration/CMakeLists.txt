sh3ds_add_test(TestReplayPipeline TestReplayPipeline.cpp Pipeline integration)
target_link_libraries(TestReplayPipeline PRIVATE SH3DS::Core SH3DS::Capture SH3DS::FSM SH3DS::Vision)

sh3ds_add_test(TestMjpegPipeline TestMjpegPipeline.cpp Pipeline integration)
target_link_libraries(TestMjpegPipeline PRIVATE SH3DS::Core SH3DS::Capture SH3DS::FSM SH3DS::Vision)

sh3ds_add_test(TestXYStarterFennekinReplay TestXYStarterFennekinReplay.cpp FSM integration)
target_link_libraries(TestXYStarterFennekinReplay PRIVATE
    SH3DS::Core SH3DS::Capture SH3DS::FSM SH3DS::Vision SH3DS::Pipeline)
target_compile_definitions(TestXYStarterFennekinReplay PRIVATE
    SH3DS_REPO_ROOT="${CMAKE_SOURCE_DIR}")

sh3ds_add_test(TestSoftResetLoop TestSoftResetLoop.cpp Pipeline integration)
target_link_libraries(TestSoftResetLoop PRIVATE
    SH3DS::Core SH3DS::Capture SH3DS::FSM SH3DS::Vision
    SH3DS::Strategy SH3DS::Pipeline SH3DS::Input)
target_compile_definitions(TestSoftResetLoop PRIVATE
    SH3DS_REPO_ROOT="${CMAKE_SOURCE_DIR}")
