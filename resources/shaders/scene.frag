// SPDX-License-Identifier: MPL-2.0
#version 450
layout(location=0) in vec3 worldPosition;
layout(location=1) in vec3 worldNormal;
layout(location=0) out vec4 result;
layout(set=0,binding=0,std140) uniform Camera { mat4 viewProjection; vec4 eye; } camera;
layout(push_constant) uniform Object { vec4 position; vec4 rotation; vec4 scale; vec4 color; vec4 properties; } object;
const float PI=3.141592653589793;
void main(){
    vec3 n=normalize(worldNormal);if(!gl_FrontFacing)n=-n;
    vec3 v=normalize(camera.eye.xyz-worldPosition),l=normalize(vec3(-0.5,0.9,0.6)),h=normalize(v+l);
    float nv=max(dot(n,v),0.001),nl=max(dot(n,l),0.0),nh=max(dot(n,h),0.0),vh=max(dot(v,h),0.0);
    vec3 base=max(object.color.rgb,vec3(0));float metal=clamp(object.properties.x,0,1),rough=clamp(object.properties.y,0.045,1);
    float a=rough*rough,a2=a*a,d=a2/(PI*pow(nh*nh*(a2-1)+1,2));
    float gv=2*nv/(nv+sqrt(a2+(1-a2)*nv*nv)),gl=2*nl/(nl+sqrt(a2+(1-a2)*nl*nl));
    vec3 f0=mix(vec3(0.04),base,metal),f=f0+(1-f0)*pow(1-vh,5);
    vec3 light=((1-f)*(1-metal)*base/PI+d*gv*gl*f/(4*nv*max(nl,0.001)))*nl*2.8;
    light+=base*max(object.properties.w,0.0)*(0.06+0.09*max(n.y,0))+base*max(object.properties.z,0.0);
    vec3 mapped=light/(1+light);result=vec4(pow(mapped,vec3(1.0/2.2)),1);
}
