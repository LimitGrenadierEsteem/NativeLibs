RaytracingAccelerationStructure Scene : register(t0);
RWByteAddressBuffer Result : register(u0);
[numthreads(2,1,1)]
void main(uint3 id : SV_DispatchThreadID) {
    RayDesc ray;
    ray.Origin = id.x == 0 ? float3(0.25,0.25,-1.0) : float3(2.0,2.0,-1.0);
    ray.Direction = float3(0.0,0.0,1.0);
    ray.TMin = 0.001;
    ray.TMax = 10.0;
    RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
    q.TraceRayInline(Scene, RAY_FLAG_NONE, 255, ray);
    while(q.Proceed()) {}
    bool hit = q.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    Result.Store(id.x*8, hit ? 1 : 0);
    Result.Store(id.x*8+4, hit ? asuint(q.CommittedRayT()) : 0);
}
