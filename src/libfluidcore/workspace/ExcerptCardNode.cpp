#include "workspace/ExcerptCardNode.h"

#include <algorithm>
#include <utility>

namespace FluidCore {

namespace {

Rectangle clampNormalizedRect(const Rectangle& r) {
    double x = std::clamp(r.x, 0.0, 1.0);
    double y = std::clamp(r.y, 0.0, 1.0);
    double maxW = 1.0 - x;
    double maxH = 1.0 - y;
    double w = std::clamp(r.w, 0.0, maxW);
    double h = std::clamp(r.h, 0.0, maxH);
    return {x, y, w, h};
}

} // namespace

ExcerptCardNode::ExcerptCardNode(std::string id, Rectangle bounds, std::string sourceDocId,
                                 size_t sourcePageNo, Rectangle sourceNormalizedRect,
                                 std::string textSnippet, bool isImageExcerpt, Color color,
                                 uint64_t creationTimestamp)
    : m_id(std::move(id)), m_bounds(bounds), m_sourceDocId(std::move(sourceDocId)),
      m_sourcePageNo(sourcePageNo),
      m_sourceNormalizedRect(clampNormalizedRect(sourceNormalizedRect)),
      m_textSnippet(std::move(textSnippet)), m_kind(isImageExcerpt ? Kind::Image : Kind::Text),
      m_color(color), m_creationTimestamp(creationTimestamp) {}

ExcerptCardNode::ExcerptCardNode(std::string id, Rectangle bounds, std::string text, Color color,
                                 uint64_t creationTimestamp)
    : m_id(std::move(id)), m_bounds(bounds), m_textSnippet(std::move(text)), m_kind(Kind::Note),
      m_color(color), m_creationTimestamp(creationTimestamp) {}

std::unique_ptr<ExcerptCardNode> ExcerptCardNode::makeNote(std::string id, Rectangle bounds,
                                                           std::string text, Color color,
                                                           uint64_t creationTimestamp) {
    return std::unique_ptr<ExcerptCardNode>(
        new ExcerptCardNode(std::move(id), bounds, std::move(text), color, creationTimestamp));
}

std::unique_ptr<WorkspaceNode> ExcerptCardNode::clone() const {
    return std::make_unique<ExcerptCardNode>(*this);
}

void ExcerptCardNode::setSourceNormalizedRect(const Rectangle& rect) {
    m_sourceNormalizedRect = clampNormalizedRect(rect);
}

void ExcerptCardNode::addTag(std::string tag) {
    if (tag.empty()) {
        return;
    }
    if (!hasTag(tag)) {
        m_tags.push_back(std::move(tag));
    }
}

bool ExcerptCardNode::hasTag(const std::string& tag) const {
    return std::find(m_tags.begin(), m_tags.end(), tag) != m_tags.end();
}

} // namespace FluidCore
