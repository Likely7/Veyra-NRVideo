// Keep full-resolution pixels and reduced observations in the same metric.
float NrTemporalGuideChannel(float c){
    // The matching tolerance must distinguish visible changes in shadows,
    // not treat a several-fold linear-light change as the same observation.
    // Retain the bounded signed HDR mapping, then use the sRGB transfer for
    // guide distance only. Residuals and the output remain signed linear.
    float mapped=abs(c)/(1+abs(c));
    return sign(c)*(mapped<=.0031308?12.92*mapped:1.055*pow(mapped,1.0/2.4)-.055);
}
float3 NrTemporalGuide(float3 c){return float3(NrTemporalGuideChannel(c.r),NrTemporalGuideChannel(c.g),NrTemporalGuideChannel(c.b));}
