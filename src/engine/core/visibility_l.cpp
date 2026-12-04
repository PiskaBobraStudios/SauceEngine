#include "visibility_l.h"
#include "gl_ext_l.h"
#include <GLFW/glfw3.h>
#include <cmath>
#include <algorithm>

void FrustumCuller::extractFromCurrentGL(const Vec3& camPos, float backRadius) {
    cameraPos = camPos;
    backBufferRadius = backRadius;

    float proj[16]{};
    float modl[16]{};
    float clip[16]{};
    glGetFloatv(GL_PROJECTION_MATRIX, proj);
    glGetFloatv(GL_MODELVIEW_MATRIX, modl);

    for (int col = 0; col < 4; ++col) {
        const float m0 = modl[col * 4 + 0];
        const float m1 = modl[col * 4 + 1];
        const float m2 = modl[col * 4 + 2];
        const float m3 = modl[col * 4 + 3];
        clip[col * 4 + 0] = m0 * proj[0] + m1 * proj[4] + m2 * proj[8] + m3 * proj[12];
        clip[col * 4 + 1] = m0 * proj[1] + m1 * proj[5] + m2 * proj[9] + m3 * proj[13];
        clip[col * 4 + 2] = m0 * proj[2] + m1 * proj[6] + m2 * proj[10] + m3 * proj[14];
        clip[col * 4 + 3] = m0 * proj[3] + m1 * proj[7] + m2 * proj[11] + m3 * proj[15];
    }

    auto setPlane = [&](int idx, float a, float b, float c, float d) {
        const float len = std::sqrt(a * a + b * b + c * c);
        if (len > 1.0e-6f) {
            const float inv = 1.0f / len;
            planes[idx] = { a * inv, b * inv, c * inv, d * inv };
        } else {
            planes[idx] = { 0.0f, 0.0f, 0.0f, 1.0f };
        }
    };

    setPlane(0, clip[3] - clip[0], clip[7] - clip[4], clip[11] - clip[8], clip[15] - clip[12]);
    setPlane(1, clip[3] + clip[0], clip[7] + clip[4], clip[11] + clip[8], clip[15] + clip[12]);
    setPlane(2, clip[3] + clip[1], clip[7] + clip[5], clip[11] + clip[9], clip[15] + clip[13]);
    setPlane(3, clip[3] - clip[1], clip[7] - clip[5], clip[11] - clip[9], clip[15] - clip[13]);
    setPlane(4, clip[3] - clip[2], clip[7] - clip[6], clip[11] - clip[10], clip[15] - clip[14]);
    setPlane(5, clip[3] + clip[2], clip[7] + clip[6], clip[11] + clip[10], clip[15] + clip[14]);

    valid = true;
}

bool FrustumCuller::isInBackBuffer(const Vec3& mn, const Vec3& mx) const {
    if (backBufferRadius <= 0.0f) return false;
    const float cx = std::max(mn.x, std::min(cameraPos.x, mx.x));
    const float cy = std::max(mn.y, std::min(cameraPos.y, mx.y));
    const float cz = std::max(mn.z, std::min(cameraPos.z, mx.z));
    const float dx = cameraPos.x - cx;
    const float dy = cameraPos.y - cy;
    const float dz = cameraPos.z - cz;
    return (dx * dx + dy * dy + dz * dz) <= (backBufferRadius * backBufferRadius);
}

bool FrustumCuller::isAABBInFrustum(const Vec3& mn, const Vec3& mx) const {
    if (!valid) return true;
    for (int i = 0; i < 6; ++i) {
        const Plane& p = planes[i];
        const float px = (p.a >= 0.0f) ? mx.x : mn.x;
        const float py = (p.b >= 0.0f) ? mx.y : mn.y;
        const float pz = (p.c >= 0.0f) ? mx.z : mn.z;
        if (p.a * px + p.b * py + p.c * pz + p.d < -1.0f) return false;
    }
    return true;
}

bool FrustumCuller::isAABBVisible(const Vec3& mn, const Vec3& mx) const {
    if (!valid) return true;
    if (isInBackBuffer(mn, mx)) return true;
    return isAABBInFrustum(mn, mx);
}

bool FrustumCuller::isSphereVisible(const Vec3& center, float radius) const {
    if (!valid) return true;
    const Vec3 d = center - cameraPos;
    const float rTotal = radius + backBufferRadius;
    if (d.x * d.x + d.y * d.y + d.z * d.z <= rTotal * rTotal) return true;
    for (int i = 0; i < 6; ++i) {
        const Plane& p = planes[i];
        if (p.a * center.x + p.b * center.y + p.c * center.z + p.d < -radius) return false;
    }
    return true;
}

OcclusionCuller_L::~OcclusionCuller_L() {
    shutdown();
}

void OcclusionCuller_L::shutdown() {
    GLExtFunctions& ext = GetGLExt();
    if (ext.hasOcclusionQuery && ext.DeleteQueries) {
        std::vector<GLuint> ids;
        ids.reserve(m_slots.size());
        for (const auto& s : m_slots) {
            if (s.queryId) ids.push_back(s.queryId);
        }
        if (!ids.empty()) ext.DeleteQueries(static_cast<GLsizei>(ids.size()), ids.data());
    }
    m_slots.clear();
    if (ext.hasVBO && ext.DeleteBuffers) {
        if (m_boxVbo) { ext.DeleteBuffers(1, &m_boxVbo); m_boxVbo = 0; }
        if (m_boxIbo) { ext.DeleteBuffers(1, &m_boxIbo); m_boxIbo = 0; }
    }
}

void OcclusionCuller_L::reset(int slotCount) {
    shutdown();
    if (slotCount <= 0) return;
    InitGLExt();
    GLExtFunctions& ext = GetGLExt();
    m_slots.resize(static_cast<size_t>(slotCount));
    if (ext.hasOcclusionQuery && ext.GenQueries) {
        std::vector<GLuint> ids(static_cast<size_t>(slotCount), 0);
        ext.GenQueries(static_cast<GLsizei>(slotCount), ids.data());
        for (int i = 0; i < slotCount; ++i) {
            m_slots[static_cast<size_t>(i)].queryId = ids[static_cast<size_t>(i)];
        }
    }
    if (ext.hasVBO && ext.GenBuffers && ext.BindBuffer && ext.BufferData) {
        static const float unitVerts[24] = {
            0,0,0, 1,0,0, 1,1,0, 0,1,0,
            0,0,1, 1,0,1, 1,1,1, 0,1,1
        };
        static const unsigned short unitIndices[36] = {
            0,2,1, 0,3,2,
            4,5,6, 4,6,7,
            0,1,5, 0,5,4,
            2,3,7, 2,7,6,
            0,4,7, 0,7,3,
            1,2,6, 1,6,5
        };
        ext.GenBuffers(1, &m_boxVbo);
        ext.BindBuffer(GL_ARRAY_BUFFER, m_boxVbo);
        ext.BufferData(GL_ARRAY_BUFFER, sizeof(unitVerts), unitVerts, GL_STATIC_DRAW);
        ext.BindBuffer(GL_ARRAY_BUFFER, 0);

        ext.GenBuffers(1, &m_boxIbo);
        ext.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_boxIbo);
        ext.BufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(unitIndices), unitIndices, GL_STATIC_DRAW);
        ext.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    }
}

void OcclusionCuller_L::collectResults() {
    GLExtFunctions& ext = GetGLExt();
    if (!ext.hasOcclusionQuery || !ext.GetQueryObjectuiv) return;
    for (auto& slot : m_slots) {
        if (!slot.pending || !slot.queryId) continue;
        GLuint available = 0;
        ext.GetQueryObjectuiv(slot.queryId, GL_QUERY_RESULT_AVAILABLE, &available);
        if (!available) continue;
        GLuint samples = 1;
        ext.GetQueryObjectuiv(slot.queryId, GL_QUERY_RESULT, &samples);
        slot.pending = false;
        slot.hasResult = true;
        if (samples == 0) {
            ++slot.occludedStreak;
            if (slot.occludedStreak >= 2) slot.occluded = true;
        } else {
            slot.occludedStreak = 0;
            slot.occluded = false;
        }
    }
}

void OcclusionCuller_L::beginQueryPass() {
    GLExtFunctions& ext = GetGLExt();
    if (!ext.hasOcclusionQuery || m_inPass) return;
    m_inPass = true;
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_FALSE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_CULL_FACE);
    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_BLEND);
    glDisable(GL_ALPHA_TEST);
    if (ext.hasShaders && ext.UseProgram) ext.UseProgram(0);
    if (m_boxVbo && m_boxIbo && ext.hasVBO) {
        ext.BindBuffer(GL_ARRAY_BUFFER, m_boxVbo);
        ext.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_boxIbo);
        glEnableClientState(GL_VERTEX_ARRAY);
        glVertexPointer(3, GL_FLOAT, 0, nullptr);
    }
}

void OcclusionCuller_L::issueAABBQuery(int slotIndex, const Vec3& mn, const Vec3& mx, const Vec3& cameraPos, float margin) {
    if (!m_inPass || slotIndex < 0 || slotIndex >= static_cast<int>(m_slots.size())) return;
    QuerySlot& slot = m_slots[static_cast<size_t>(slotIndex)];
    if (!slot.queryId || slot.pending) return;

    const float inflate = 6.0f;
    const Vec3 qmn{mn.x - inflate, mn.y - inflate, mn.z - inflate};
    const Vec3 qmx{mx.x + inflate, mx.y + inflate, mx.z + inflate};

    if (cameraPos.x >= qmn.x - margin && cameraPos.x <= qmx.x + margin &&
        cameraPos.y >= qmn.y - margin && cameraPos.y <= qmx.y + margin &&
        cameraPos.z >= qmn.z - margin && cameraPos.z <= qmx.z + margin) {
        slot.occluded = false;
        slot.occludedStreak = 0;
        slot.hasResult = true;
        return;
    }

    GLExtFunctions& ext = GetGLExt();
    const GLenum target = ext.hasAnySamplesPassed ? GL_ANY_SAMPLES_PASSED : GL_SAMPLES_PASSED;
    ext.BeginQuery(target, slot.queryId);

    if (m_boxVbo && m_boxIbo && ext.hasVBO) {
        glPushMatrix();
        glTranslatef(qmn.x, qmn.y, qmn.z);
        glScalef(std::max(0.1f, qmx.x - qmn.x), std::max(0.1f, qmx.y - qmn.y), std::max(0.1f, qmx.z - qmn.z));
        glDrawElements(GL_TRIANGLES, 36, GL_UNSIGNED_SHORT, nullptr);
        glPopMatrix();
    } else {
        glBegin(GL_QUADS);
        glVertex3f(qmn.x, qmn.y, qmn.z); glVertex3f(qmx.x, qmn.y, qmn.z); glVertex3f(qmx.x, qmx.y, qmn.z); glVertex3f(qmn.x, qmx.y, qmn.z);
        glVertex3f(qmn.x, qmn.y, qmx.z); glVertex3f(qmx.x, qmn.y, qmx.z); glVertex3f(qmx.x, qmx.y, qmx.z); glVertex3f(qmn.x, qmx.y, qmx.z);
        glVertex3f(qmn.x, qmn.y, qmn.z); glVertex3f(qmx.x, qmn.y, qmn.z); glVertex3f(qmx.x, qmn.y, qmx.z); glVertex3f(qmn.x, qmn.y, qmx.z);
        glVertex3f(qmn.x, qmx.y, qmn.z); glVertex3f(qmx.x, qmx.y, qmn.z); glVertex3f(qmx.x, qmx.y, qmx.z); glVertex3f(qmn.x, qmx.y, qmx.z);
        glVertex3f(qmn.x, qmn.y, qmn.z); glVertex3f(qmn.x, qmx.y, qmn.z); glVertex3f(qmn.x, qmx.y, qmx.z); glVertex3f(qmn.x, qmn.y, qmx.z);
        glVertex3f(qmx.x, qmn.y, qmn.z); glVertex3f(qmx.x, qmx.y, qmn.z); glVertex3f(qmx.x, qmx.y, qmx.z); glVertex3f(qmx.x, qmn.y, qmx.z);
        glEnd();
    }

    ext.EndQuery(target);
    slot.pending = true;
}

void OcclusionCuller_L::endQueryPass() {
    if (!m_inPass) return;
    GLExtFunctions& ext = GetGLExt();
    if (m_boxVbo && m_boxIbo && ext.hasVBO) {
        glDisableClientState(GL_VERTEX_ARRAY);
        ext.BindBuffer(GL_ARRAY_BUFFER, 0);
        ext.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    }
    glPopClientAttrib();
    glPopAttrib();
    m_inPass = false;
}

bool OcclusionCuller_L::isOccluded(int slotIndex) const {
    if (slotIndex < 0 || slotIndex >= static_cast<int>(m_slots.size())) return false;
    const QuerySlot& slot = m_slots[static_cast<size_t>(slotIndex)];
    return slot.hasResult && slot.occluded;
}