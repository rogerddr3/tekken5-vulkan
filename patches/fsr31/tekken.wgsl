// Game-specific inputs for FidelityFX. The source is the GS front buffer and its depth surface.
struct Input { source:vec2<u32>, render:vec2<u32>, colorBase:u32, depthBase:u32, reset:u32, previousColorBase:u32, jitter:vec2<f32>, reserved:vec2<f32> }
@group(0) @binding(0) var<uniform> cfg:Input;
@group(0) @binding(1) var<storage,read> words:array<u32>;
@group(0) @binding(2) var current:texture_storage_2d<rgba16float,write>;
@group(0) @binding(3) var depth:texture_storage_2d<r32float,write>;
@group(0) @binding(9) var stableLuma:texture_storage_2d<r16float,write>;
fn sampleColor(p:vec2<i32>)->vec3<f32>{
    let q=vec2<u32>(clamp(p,vec2<i32>(0),vec2<i32>(cfg.source)-1));
    let i=q.y*cfg.source.x+q.x;
    let color=unpack4x8unorm(words[cfg.colorBase+i]).rgb;
    if(cfg.colorBase==cfg.previousColorBase){return color;}
    return 0.5*(color+unpack4x8unorm(words[cfg.previousColorBase+i]).rgb);
}
@compute @workgroup_size(8,8) fn unpack(@builtin(global_invocation_id) id:vec3<u32>){
    let p=id.xy;
    if(any(p>=cfg.render)){return;}
    // Sample the fully composed GS picture on the same subpixel grid expected by FSR.
    let scale=vec2<f32>(cfg.source)/vec2<f32>(cfg.render);
    let center=(vec2<f32>(p)+0.5)*scale-0.5;
    let at=center-cfg.jitter*scale;
    // Estimate motion on a fixed grid, so a stationary edge always has zero velocity.
    let fixedColor=sampleColor(vec2<i32>(floor(center+0.5)));
    textureStore(stableLuma,p,vec4<f32>(dot(fixedColor,vec3<f32>(0.2126,0.7152,0.0722))));
    let q=vec2<i32>(floor(at)); let f=fract(at);
    let c=mix(mix(sampleColor(q),sampleColor(q+vec2(1,0)),f.x),mix(sampleColor(q+vec2(0,1)),sampleColor(q+vec2(1,1)),f.x),f.y);
    let near=vec2<u32>(clamp(round(at),vec2<f32>(0),vec2<f32>(cfg.source)-1.0));
    textureStore(current,p,vec4<f32>(select(c/12.92,pow((c+0.055)/1.055,vec3<f32>(2.4)),c>vec3<f32>(0.04045)),1));
    textureStore(depth,p,vec4<f32>(bitcast<f32>(words[cfg.depthBase+near.y*cfg.source.x+near.x])));
}
@group(0) @binding(4) var cur:texture_2d<f32>;
@group(0) @binding(5) var prev:texture_2d<f32>;
@group(0) @binding(6) var motion:texture_storage_2d<rg16float,write>;
@group(0) @binding(7) var reactive:texture_storage_2d<r8unorm,write>;
fn signal(t:texture_2d<f32>,p:vec2<i32>)->f32{
    return textureLoad(t,clamp(p,vec2<i32>(0),vec2<i32>(cfg.render)-1),0).r;
}
// Reuse the current-frame pattern for every candidate. Four corner samples and the
// center distinguish edges in both axes. Refine the best match down to one pixel.
struct Pattern { corners:vec4<f32>, center:f32 }
fn pattern(t:texture_2d<f32>,p:vec2<i32>)->Pattern{
    return Pattern(vec4<f32>(signal(t,p+vec2(-2,-2)),signal(t,p+vec2(2,-2)),
                             signal(t,p+vec2(-2,2)),signal(t,p+vec2(2,2))),signal(t,p));
}
fn cost(reference:Pattern,p:vec2<i32>,v:vec2<i32>)->f32{
    let candidate=pattern(prev,p+v);
    let error=dot(abs(reference.corners-candidate.corners),vec4<f32>(0.2))+0.2*abs(reference.center-candidate.center);
    return error+0.00012*length(vec2<f32>(v));
}
@compute @workgroup_size(8,8) fn flow(@builtin(global_invocation_id) id:vec3<u32>){
    let tile=vec2<i32>(id.xy)*4;
    if(any(tile>=vec2<i32>(cfg.render))){return;}
    let p=tile+2; var v=vec2<i32>(0);
    if(cfg.reset==0u){
        let reference=pattern(cur,p);
        var best=cost(reference,p,v);
        for(var step=8;step>=1 && best>0.004;step/=2){
            let origin=v;
            for(var y=-1;y<=1;y++){for(var x=-1;x<=1;x++){
                if(x==0 && y==0){continue;}
                let candidate=origin+vec2(x,y)*step;
                let e=cost(reference,p,candidate);if(e<best){best=e;v=candidate;}
            }}
        }
    }
    for(var y=0;y<4;y++){for(var x=0;x<4;x++){
        let q=tile+vec2(x,y);if(any(q>=vec2<i32>(cfg.render))){continue;}
        let delta=abs(signal(cur,q)-signal(prev,q+v));
        let reliable=cfg.reset==0u && delta<0.18;
        let velocity=select(vec2<f32>(0),vec2<f32>(v),reliable);
        textureStore(motion,q,vec4<f32>(velocity/vec2<f32>(cfg.render),0,0));
        textureStore(reactive,q,vec4<f32>(select(clamp(delta*3.0,0.0,1.0),1.0,!reliable)));
    }}
}
@group(0) @binding(8) var result:texture_2d<f32>;
@group(0) @binding(10) var presentationSampler:sampler;
struct Vertex { @builtin(position) pos:vec4<f32>, @location(0) uv:vec2<f32> }
@vertex fn vs(@builtin(vertex_index) i:u32)->Vertex{
    let p=vec2<f32>(f32((i<<1u)&2u),f32(i&2u));return Vertex(vec4<f32>(p*2.0-1.0,0,1),vec2<f32>(p.x,1.0-p.y));
}
@fragment fn display(v:Vertex)->@location(0) vec4<f32>{
    let c=max(textureSampleLevel(result,presentationSampler,v.uv,0.0).rgb,vec3<f32>(0));
    return vec4<f32>(select(12.92*c,1.055*pow(c,vec3<f32>(1.0/2.4))-0.055,c>vec3<f32>(0.0031308)),1);
}
