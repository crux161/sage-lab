// SPDX-License-Identifier: MPL-2.0
#version 450
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(set=0,binding=0,std140) uniform Camera { mat4 viewProjection; vec4 eye; } camera;
layout(push_constant) uniform Object { vec4 position; vec4 rotation; vec4 scale; vec4 color; vec4 properties; } object;
layout(location=0) out vec3 worldPosition;
layout(location=1) out vec3 worldNormal;
vec3 rotate(vec4 q,vec3 v){return v+2.0*cross(q.xyz,cross(q.xyz,v)+q.w*v);}
void main(){
    worldPosition=object.position.xyz+rotate(object.rotation,position*object.scale.xyz);
    worldNormal=normalize(rotate(object.rotation,normal/object.scale.xyz));
    gl_Position=camera.viewProjection*vec4(worldPosition,1);
}
