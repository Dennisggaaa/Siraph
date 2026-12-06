-keep class com.suraph.loader.** { *; }
-keepclassmembers class com.suraph.loader.** {
    native <methods>;
    public *;
}
-keep class com.suraph.loader.MainActivity { *; }
-keep class com.suraph.loader.RootChecker { *; }
-dontwarn com.suraph.**
