#include "Android/AndroidApp.h"
#include <android_native_app_glue.h>

extern "C" void android_main(struct android_app* state) {
    nova::AndroidEngineApp engineApp(state);
    engineApp.Run();
}
