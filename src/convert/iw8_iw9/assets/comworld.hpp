#pragma once

namespace zonetool::iw8::converter::iw9::comworld
{
	zonetool::iw9::ComWorld* convert(ComWorld* asset, utils::memory::allocator& allocator);
	void dump(ComWorld* asset);
}
