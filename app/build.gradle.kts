plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android") version "1.9.22"
}

// Release signing reads four environment variables. When TMNT_RELEASE_KEYSTORE is unset or blank,
// the release build falls back to the debug key, so an unconfigured build still produces an installable APK.
val releaseKeystorePath: String? = System.getenv("TMNT_RELEASE_KEYSTORE")?.takeIf { it.isNotBlank() }

android {
    namespace = "com.tmnt2007.port"
    compileSdk = 34
    ndkVersion = "26.3.11579264"

    defaultConfig {
        applicationId = "com.tmnt2007.port"
        minSdk = 29 // Android 10+ like reSOT baseline — Vulkan 1.0
        targetSdk = 34
        // Build identity a screenshot can carry. `versionCode` stays the app's own counter — it must only
        // ever increase for `adb install -r` — while `versionName` gains the commit and run id when Gradle
        // is invoked with them. Three published previews all reported
        // `0.10.0-pc-static-geometry-preview (19)`, so the honest answer to "is the APK in my hand the one
        // you meant?" was "go compare release pages"; the diagnostics screen now prints the label itself.
        // Floored at the checked-in counter, so a runner whose id happens to be smaller than what a device
        // already has cannot produce an APK that `adb install -r` refuses; the label carries the identity
        // either way, and only the counter has to increase.
        versionCode = maxOf(19, (findProperty("tmnt.versionCode") as? String)?.toIntOrNull() ?: 19)
        versionName = (findProperty("tmnt.buildLabel") as? String)
            ?.takeIf { it.isNotBlank() }
            ?.let { "0.10.0-pc-static-geometry-preview+$it" }
            ?: "0.10.0-pc-static-geometry-preview"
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

    signingConfigs {
        create("release") {
            if (releaseKeystorePath != null) {
                storeFile = file(releaseKeystorePath)
                storePassword = System.getenv("TMNT_RELEASE_STORE_PASSWORD")
                keyAlias = System.getenv("TMNT_RELEASE_KEY_ALIAS")
                keyPassword = System.getenv("TMNT_RELEASE_KEY_PASSWORD")
            }
        }
    }

    buildTypes {
        getByName("debug") {
            isDebuggable = true
        }
        getByName("release") {
            // Signed with the release keystore when TMNT_RELEASE_KEYSTORE is set; otherwise with the debug key,
            // which installs on a device but is not a store-signed build.
            signingConfig = if (releaseKeystorePath != null) signingConfigs.getByName("release") else signingConfigs.getByName("debug")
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
