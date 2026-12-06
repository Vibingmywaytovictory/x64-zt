#pragma once
#include "../iw6.hpp"

namespace zonetool::iw6
{
	class vertex_decl : public zonetool::vertex_decl<MaterialVertexDeclaration, ASSET_TYPE_VERTEXDECL, XAssetType, XAssetHeader, XAssetEntry, XFileBlock>
	{
	public:
		void write(zone_base* zone, zone_buffer* buf) override
		{
			auto* data = static_cast<MaterialVertexDeclaration*>(this->pointer());
			auto* dest = buf->write(data);
			std::memset(dest->routing.decl, 0, sizeof(dest->routing.decl)); // runtime input layouts

			buf->push_stream(XFILE_BLOCK_VIRTUAL);
			dest->name = buf->write_str(this->name());
			buf->pop_stream();
		}
	};
}