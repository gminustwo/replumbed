// Replumbed's Android app: libmain.so (../../CMakeLists.txt) run by SDL's activity (ReplumbedActivity), and libSDL2.so.
// tools/package/android.sh builds it for a release.
plugins {
    id("com.android.application")
}

// The version is the program's (../../CMakeLists.txt); a playtest build's letter goes into its name only.
val lists = rootProject.file("../CMakeLists.txt").readText()
fun fromLists(name: String): String = Regex("""set\($name "([^"]*)"\)""").find(lists)?.groupValues?.get(1) ?: error("no $name")
val version = fromLists("NSMB_VERSION")
val letter = fromLists("NSMB_PLAYTEST")
val code = version.split(".").map { it.toInt() }.let { it[0] * 10000 + it[1] * 100 + it[2] }

// The HD maker (tools/hd/build_android.sh): without NSMB_HD_ANDROID the app takes only packs that were made elsewhere.
val hd: String? = System.getenv("NSMB_HD_ANDROID")

fun given(name: String): String {
    val value = (project.findProperty("nsmb.$name") as String?) ?: System.getenv("NSMB_" + name.uppercase())
        ?: error("nsmb.$name is needed: -Pnsmb.$name=<path> (gradle.properties)")
    return file(value).absolutePath.replace('\\', '/')
}
val sdl = given("sdl2")
val jobs = (project.findProperty("nsmb.jobs") as String?) ?: "8"

android {
    namespace = "io.github.gminustwo.replumbed"
    compileSdk = 35
    ndkVersion = "27.3.13750724"

    defaultConfig {
        applicationId = "io.github.gminustwo.replumbed"
        minSdk = 29
        targetSdk = 35
        versionCode = code
        versionName = version + letter
        ndk {
            abiFilters += listOf("arm64-v8a")       // (the game's program is built for it)
        }
        externalNativeBuild {
            cmake {
                arguments(
                    "-DNSMB_GAME_PROGRAM=${given("game")}",
                    "-DNSMB_SDL2_SOURCE=$sdl",
                    "-DNSMB_ZSTD_SOURCE=${given("zstd")}",
                    "-DNSMB_NETDEPS=${given("netdeps")}",
                    "-DANDROID_STL=c++_static",
                    "-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON",     // 16 KB pages (Android 15)
                    "-DCMAKE_JOB_POOLS=nsmb=$jobs",
                    "-DCMAKE_JOB_POOL_COMPILE=nsmb",
                )
                targets("replumbed")
            }
        }
    }

    externalNativeBuild {
        cmake {
            path = file("../../CMakeLists.txt")
            version = "3.31.6"
        }
    }

    sourceSets {
        named("main") {
            java.srcDirs("src/main/java", "$sdl/android-project/app/src/main/java")
            System.getenv("NSMB_DOC")?.let { assets.srcDir(it) }        // (the licenses: tools/package/android.sh)
            hd?.let { jniLibs.srcDir("$it/lib") }
        }
    }
    // Android starts a program (the HD maker's) only from a file of its own, not out of the APK.
    packaging {
        jniLibs {
            useLegacyPackaging = hd != null
            keepDebugSymbols += "**/libnsmb-hd-files.so"        // (a zip)
        }
    }

    // NSMB_ANDROID_KEYSTORE and NSMB_ANDROID_KEYSTORE_PASS: the releases' key, always the same one. Without it the debug key.
    val keystore = System.getenv("NSMB_ANDROID_KEYSTORE")
    signingConfigs {
        if (keystore != null) {
            create("release") {
                storeFile = file(keystore)
                storePassword = System.getenv("NSMB_ANDROID_KEYSTORE_PASS")
                keyAlias = "replumbed"
                keyPassword = System.getenv("NSMB_ANDROID_KEYSTORE_PASS")
            }
        }
    }
    buildTypes {
        release {
            isMinifyEnabled = false
            signingConfig = signingConfigs.findByName("release") ?: signingConfigs.getByName("debug")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    lint {
        checkReleaseBuilds = false
    }
}

android.applicationVariants.configureEach {
    outputs.configureEach {
        (this as com.android.build.gradle.internal.api.BaseVariantOutputImpl).outputFileName =
            "replumbed-v$version$letter-android-arm64${if (buildType.name == "release") "" else "-" + buildType.name}.apk"
    }
}
