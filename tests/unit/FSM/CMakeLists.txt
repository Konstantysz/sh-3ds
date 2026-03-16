sh3ds_add_test(TestFsmTransitions TestFsmTransitions.cpp FSM unit)
target_link_libraries(TestFsmTransitions PRIVATE SH3DS::FSM)

sh3ds_add_test(TestHuntProfiles   TestHuntProfiles.cpp   FSM unit)
target_link_libraries(TestHuntProfiles PRIVATE SH3DS::FSM)
