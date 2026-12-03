import java.net.URI
import java.security.MessageDigest

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.compose)
}

android {
    namespace = "tech.akbo.inkcast"
    // Compose 1.13 needs a compileSdk of at least 37.1.
    compileSdk {
        version = release(37) { minorApiLevel = 2 }
    }

    defaultConfig {
        applicationId = "tech.akbo.inkcast"
        // 29 for MediaStore's RELATIVE_PATH, which saves frames to Pictures/Inkcast without a storage permission.
        minSdk = 29
        targetSdk = 37
        versionCode = 1
        versionName = "0.1.0"
    }

    buildFeatures {
        compose = true
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    // MediaPipe maps the model straight out of the APK, which needs it stored uncompressed.
    androidResources {
        noCompress += "task"
    }
}

/** Downloads MediaPipe's hand landmarker model and checks it against a pinned SHA-256, so the APK carries it. */
abstract class DownloadHandModel : DefaultTask() {
    @get:Input
    abstract val url: Property<String>

    @get:Input
    abstract val sha256: Property<String>

    @get:OutputDirectory
    abstract val outputDir: DirectoryProperty

    @TaskAction
    fun download() {
        val bytes = URI(url.get()).toURL().readBytes()
        val digest = MessageDigest.getInstance("SHA-256").digest(bytes).joinToString("") { "%02x".format(it) }
        check(digest == sha256.get()) { "${url.get()} has SHA-256 $digest, expected ${sha256.get()}" }
        outputDir.get().file("hand_landmarker.task").asFile.writeBytes(bytes)
    }
}

androidComponents {
    onVariants { variant ->
        val download = tasks.register<DownloadHandModel>("download${variant.name.replaceFirstChar { it.uppercase() }}HandModel") {
            url = "https://storage.googleapis.com/mediapipe-models/hand_landmarker/hand_landmarker/float16/1/hand_landmarker.task"
            sha256 = "fbc2a30080c3c557093b5ddfc334698132eb341044ccee322ccf8bcf3607cde1"
        }
        variant.sources.assets?.addGeneratedSourceDirectory(download, DownloadHandModel::outputDir)
    }
}

dependencies {
    implementation(platform(libs.compose.bom))
    implementation(libs.compose.ui)
    implementation(libs.compose.material3)
    implementation(libs.activity.compose)
    implementation(libs.camera.camera2)
    implementation(libs.camera.lifecycle)
    implementation(libs.camera.view)
    implementation(libs.mediapipe.tasks.vision)
    implementation(libs.okhttp)
    testImplementation(libs.junit)
}
