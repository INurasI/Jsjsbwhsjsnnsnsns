plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android") version "1.9.22"
}

android {
    namespace = "com.tmnt2007.port"
    compileSdk = 34
    ndkVersion = "26.3.11579264"

    defaultConfig {
        applicationId = "com.tmnt2007.port"
        minSdk = 29 // Android 10+ like reSOT baseline — Vulkan 1.0
        targetSdk = 34
        versionCode = 19
        versionName = "0.10.0-pc-static-geometry-preview"
        ndk {
            // Task талабы: arm64-v8a native
            abiFilters += "arm64-v8a"
        }
        externalNativeBuild {
            cmake {
                cppFlags += "-std=c++17"
                arguments += "-DANDROID_STL=c++_shared"
            }
        }
    }

    buildTypes {
        getByName("debug") {
            isDebuggable = true
        }
        getByName("release") {
            isMinifyEnabled = false
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions { jvmTarget = "17" }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }
    packaging { jniLibs.useLegacyPackaging = false }
    buildFeatures {
        viewBinding = false
        buildConfig = true
    }
    namespace
}

dependencies {
    implementation("androidx.core:core-ktx:1.12.0")
    implementation("androidx.appcompat:appcompat:1.6.1")
    implementation("com.google.android.material:material:1.11.0")
    implementation("androidx.constraintlayout:constraintlayout:2.1.4")
    // SAF directory-tree metadata access; no storage-wide permission required.
    implementation("androidx.documentfile:documentfile:1.0.1")
    // Read-only RAR listing (RAR4/RAR5/RAR7); no extraction into the APK.
    implementation("com.github.junrar:junrar:8.1.2")

    testImplementation("junit:junit:4.13.2")
}
