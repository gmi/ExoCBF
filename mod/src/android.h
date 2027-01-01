// Android only: the Java side of the process.
#pragma once
#include <jni.h>
#include <string>
namespace android {
void start(JavaVM* vm);
JNIEnv* env();                                         // for the calling thread; attaches it if needed
void wantFastScreen();                                 // ask for the highest refresh rate of the screen; any thread
bool openInstaller();                                  // starts the ExoCBF app, if it is there
std::string libDir();                                  // the app's folder of native libraries, ends with a separator
bool watchTouches(const std::string& unityLibrary);    // see input_android.cpp; call when the library is loaded and not yet started
}
