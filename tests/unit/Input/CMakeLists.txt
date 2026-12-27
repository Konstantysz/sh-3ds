sh3ds_add_test(TestInputEncoding      TestInputEncoding.cpp      Input unit)
target_link_libraries(TestInputEncoding PRIVATE SH3DS::Input)

sh3ds_add_test(TestLuma3DSInputAdapter TestLuma3DSInputAdapter.cpp Input unit)
target_link_libraries(TestLuma3DSInputAdapter PRIVATE SH3DS::Input)
