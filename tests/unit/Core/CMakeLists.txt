sh3ds_add_test(TestTypes            TestTypes.cpp            Core unit)
target_link_libraries(TestTypes PRIVATE SH3DS::Core SH3DS::Input)

sh3ds_add_test(TestConfig           TestConfig.cpp           Core unit)
target_link_libraries(TestConfig PRIVATE SH3DS::Core)

sh3ds_add_test(TestStatisticsStore  TestStatisticsStore.cpp  Core unit)
target_link_libraries(TestStatisticsStore PRIVATE SH3DS::Core)

sh3ds_add_test(TestConfigBottomScreen TestConfigBottomScreen.cpp Core unit)
target_link_libraries(TestConfigBottomScreen PRIVATE SH3DS::Core)
