sh3ds_add_test(TestSoftResetStrategy TestSoftResetStrategy.cpp Strategy unit)
target_link_libraries(TestSoftResetStrategy PRIVATE SH3DS::Strategy SH3DS::Input)
