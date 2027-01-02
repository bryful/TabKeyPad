import java.util.Properties

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

// 配布用の署名鍵はリポジトリに含めない。ないPCでは、リリース版は署名なしになる
val signingFolder = File(System.getProperty("user.home"), ".tabkeypad-signing")
val signingProperties = Properties().apply {
    val file = File(signingFolder, "keystore.properties")
    if (file.exists()) {
        file.inputStream().use(::load)
    }
}

android {
    namespace = "com.tabkeypad"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.tabkeypad"
        minSdk = 26
        targetSdk = 35
        versionCode = 7
        versionName = "1.0.6"
    }
    if (!signingProperties.isEmpty) {
        signingConfigs {
            create("release") {
                storeFile = File(signingFolder, signingProperties.getProperty("storeFile"))
                storePassword = signingProperties.getProperty("password")
                keyAlias = signingProperties.getProperty("keyAlias")
                keyPassword = signingProperties.getProperty("password")
            }
        }
        buildTypes {
            release {
                signingConfig = signingConfigs.getByName("release")
            }
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions {
        jvmTarget = "17"
    }
}
