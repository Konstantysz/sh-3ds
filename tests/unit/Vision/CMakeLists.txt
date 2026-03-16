sh3ds_add_test(TestShinyDetector         TestShinyDetector.cpp         Vision unit)
target_link_libraries(TestShinyDetector PRIVATE SH3DS::Vision)

sh3ds_add_test(TestFrameCorrector        TestFrameCorrector.cpp        Vision unit)
target_link_libraries(TestFrameCorrector PRIVATE SH3DS::Vision)

sh3ds_add_test(TestIntensityEventDetector TestIntensityEventDetector.cpp Vision unit)
target_link_libraries(TestIntensityEventDetector PRIVATE SH3DS::Vision)
