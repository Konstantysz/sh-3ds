sh3ds_add_test(TestOrchestrator TestOrchestrator.cpp Pipeline unit)
target_link_libraries(TestOrchestrator PRIVATE SH3DS::Pipeline SH3DS::Core SH3DS::Capture SH3DS::FSM SH3DS::Strategy)
