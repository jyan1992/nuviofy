package casa.nuviofy.tv

// WHO DOES NOT RECREATE THE SURFACE IN HDR. Recreating the first HDR frame (and the
// second one, 1.5 s later) exists because of the TCL panel (MediaTek), which only
// turns HDR mode on when the Surface is born with the decoder already in HDR. On other
// families it only costs:
// - MStar (OMX.MS.*, Shinon boxes): the hwcomposer rebuilds the overlay on every
//   GONE/VISIBLE and the screen flickers/freezes.
// - Amlogic (OMX.amlogic.*, c2.amlogic.*: Mecool, 2 GB boxes): HDR comes from the
//   HDMI output, not from the panel. On the KM7 SE (Reddit, 2.0.3) the two HDR10
//   sessions recreated the surface twice at the start and crashed inside the ART
//   (GC and AudioTrack.getTimestamp on the ExoPlayer thread) with critical memory;
//   the SDR session, with no recreation, did not crash (D1 records 66008, 66017, 65445).
// Returns the name of the family that is exempt, or null to recreate.
object RecriaHdr {
    // Media3 ExoTimeoutException.OPERATION_DETACH_SURFACE = 3.
    fun timeoutRecuperavel(codigo: Int, recriando: Boolean, operacao: Int): Boolean =
        codigo == 1003 && recriando && operacao == 3

    fun dispensa(decoders: List<String>): String? {
        if (decoders.any { it.startsWith("OMX.MS.") }) return "MStar"
        if (decoders.any { it.startsWith("OMX.amlogic.") || it.startsWith("c2.amlogic.") }) return "Amlogic"
        return null
    }
}
