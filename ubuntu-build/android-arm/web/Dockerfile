# Builds the Android guest's browser (Web.apk) without Gradle: aapt2 + javac + d8 + apksigner.
# docker buildx build -f Dockerfile --output type=local,dest=OUT .
FROM debian:bookworm-slim AS build
ARG PLATFORM=platform-31_r01
ARG R8=8.5.35
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates curl unzip zip default-jdk-headless \
      android-sdk-build-tools apksigner zipalign && rm -rf /var/lib/apt/lists/*
RUN curl -fL --retry 3 -o /p.zip https://dl.google.com/android/repository/${PLATFORM}.zip && \
    unzip -q -j /p.zip '*/android.jar' -d /sdk && rm /p.zip && \
    curl -fL --retry 3 -o /sdk/r8.jar https://dl.google.com/android/maven2/com/android/tools/r8/${R8}/r8-${R8}.jar
COPY . /src
WORKDIR /src
RUN mkdir -p /b/classes /b/dex && \
    aapt2 compile --dir res -o /b/res.zip && \
    aapt2 link -o /b/base.apk -I /sdk/android.jar --manifest AndroidManifest.xml /b/res.zip && \
    javac -nowarn --release 8 -cp /sdk/android.jar -d /b/classes $(find src -name '*.java') && \
    java -cp /sdk/r8.jar com.android.tools.r8.D8 --release --min-api 26 --lib /sdk/android.jar --output /b/dex $(find /b/classes -name '*.class') && \
    cd /b/dex && zip -q -j /b/base.apk classes.dex && \
    zipalign -f 4 /b/base.apk /b/Web.apk && \
    keytool -genkeypair -keystore /b/k.jks -storepass bootbox -keypass bootbox -alias web -keyalg RSA -keysize 2048 \
      -validity 20000 -dname "CN=Bootbox Web" 2>/dev/null && \
    apksigner sign --ks /b/k.jks --ks-pass pass:bootbox --key-pass pass:bootbox --out /b/Web-signed.apk /b/Web.apk && \
    apksigner verify /b/Web-signed.apk
FROM scratch
COPY --from=build /b/Web-signed.apk /Web.apk
