plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

android {
    namespace = "os.lumna.droid"
    compileSdk = 35

    defaultConfig {
        applicationId = "os.lumna.droid"
        minSdk = 30
        targetSdk = 35
        versionCode = (System.getenv("LUMNA_VERSION_CODE") ?: "1").toInt()
        versionName = System.getenv("LUMNA_VERSION_NAME") ?: "0.1.0"
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}

kotlin {
    compilerOptions { jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17) }
}

dependencies {
    testImplementation("junit:junit:4.13.2")
}
