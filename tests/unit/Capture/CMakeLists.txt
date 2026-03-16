sh3ds_add_test(TestFramePreprocessor          TestFramePreprocessor.cpp          Capture unit)
target_link_libraries(TestFramePreprocessor PRIVATE SH3DS::Capture)

sh3ds_add_test(TestFramePreprocessorDualScreen TestFramePreprocessorDualScreen.cpp Capture unit)
target_link_libraries(TestFramePreprocessorDualScreen PRIVATE SH3DS::Capture)

sh3ds_add_test(TestFileFrameSourceSeek TestFileFrameSourceSeek.cpp Capture unit)
target_link_libraries(TestFileFrameSourceSeek PRIVATE SH3DS::Capture)

sh3ds_add_test(TestVideoFrameSource    TestVideoFrameSource.cpp    Capture unit)
target_link_libraries(TestVideoFrameSource PRIVATE SH3DS::Capture)

sh3ds_add_test(TestMjpegFrameSource    TestMjpegFrameSource.cpp    Capture unit)
target_link_libraries(TestMjpegFrameSource PRIVATE SH3DS::Capture)

sh3ds_add_test(TestScreenDetector      TestScreenDetector.cpp      Capture unit)
target_link_libraries(TestScreenDetector PRIVATE SH3DS::Capture)
