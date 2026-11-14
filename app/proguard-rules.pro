# Keep JNI bridges — native lib is loaded via System.loadLibrary
-keep class com.tmnt2007.port.MainActivity { *; }
-keepclasseswithmembernames class * { native <methods>; }
