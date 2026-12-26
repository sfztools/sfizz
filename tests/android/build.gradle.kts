// Loads an instrument through the public file API of sfizz, on an Android
// emulator that Gradle downloads and starts:
//
//   ./gradlew emulatorDebugAndroidTest

plugins {
    id("com.android.application") version "9.5.0"
}

// The emulator has the architecture of this computer
val emulatorAbi = if (System.getProperty("os.arch") == "aarch64") "arm64-v8a" else "x86_64"

android {
    namespace = "org.sfztools.sfizz.filetest"
    compileSdk = 36

    defaultConfig {
        minSdk = 24
        targetSdk = 36
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
        ndk {
            abiFilters += emulatorAbi
        }
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
        }
    }

    sourceSets {
        getByName("main") {
            // The samples are those of the other tests
            assets.directories += "../TestFiles"
        }
    }

    testOptions {
        managedDevices {
            localDevices {
                create("emulator") {
                    device = "Pixel 2"
                    apiLevel = 34
                    systemImageSource = "aosp-atd"
                    testedAbi = emulatorAbi
                }
            }
        }
    }
}

dependencies {
    androidTestImplementation("androidx.test:runner:1.7.0")
    androidTestImplementation("androidx.test.ext:junit:1.3.0")
}
