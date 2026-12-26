# O SDL e o nucleo C chamam estas classes por JNI: nada de renomear/remover.
-keep class org.libsdl.app.** { *; }
-keep class casa.nuviofy.tv.** { *; }
-keepclasseswithmembernames,includedescriptorclasses class * {
    native <methods>;
}
# DefaultRenderersFactory carrega o decoder FFmpeg por reflexao.
-keep class androidx.media3.decoder.ffmpeg.** { *; }
# Casa (2026-12-18): AssLegenda wraps the MKV extractor's output through this private field (by name).
-keepclassmembers class androidx.media3.extractor.mkv.MatroskaExtractor {
    private androidx.media3.extractor.ExtractorOutput extractorOutput;
}
