#pragma once

#include <cstddef>
#include <cstring>

// CPU shadow copy of a constant buffer. Returns the same dirty prefix as
// applying each float4 separately; it never treats signed zero or a NaN
// payload as equivalent to different bytes. No upload or resource lifetime
// policy is changed here.
namespace UniformVec4BulkWrite {
inline constexpr std::size_t VecBytes=4*sizeof(float);
inline std::size_t CopyChangedPrefix(void* buffer,std::size_t capacity,int first,
	const void* values,std::size_t count) {
	if (!buffer || !values || first<0 || !count) return 0;
	const auto index=static_cast<std::size_t>(first);
	if (index>=capacity || count>capacity-index) return 0;
	auto* dst=static_cast<unsigned char*>(buffer)+index*VecBytes;
	const auto* src=static_cast<const unsigned char*>(values);
	if (std::memcmp(dst,src,count*VecBytes)==0) return 0;
	// Locate the last touched vec4 so unchanged trailing slots do not expand
	// the D3D12 upload. Changed and unchanged prefixes have identical bytes.
	while (count>1 && std::memcmp(dst+(count-1)*VecBytes,src+(count-1)*VecBytes,VecBytes)==0) --count;
	std::memmove(dst,src,count*VecBytes);
	return (index+count)*VecBytes;
}
}
