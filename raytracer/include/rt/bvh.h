// ============================================================================
//  rt/bvh.h  —— 中位数分割 BVH、近子树优先遍历与遮挡提前退出（步骤 7）
// ============================================================================
//  模块职责
//  ---------------------------------------------------------------------------
//  1. 为每个图元（球/三角形）的包围盒与质心建立层次包围盒；
//  2. 按“质心跨度最大的轴”做中位数分割，叶内保留 4–8 个图元；
//  3. closestHit：近子树优先遍历，动态收紧最近命中上界；
//  4. occluded：任意命中即返回 true，不维护最近距离，可提前退出；
//  5. 统计 AABB 测试次数、节点访问次数、图元测试次数。
//
//  为什么用中位数而不是 SAH
//  ---------------------------------------------------------------------------
//  方案要求“按质心跨度最大的轴做中位数分割”，实现简单、构建 O(n log n)、
//  对静态场景已经足够；SAH 可以后续替换 buildNode 的分割策略，不影响遍历。
//
//  退化处理
//  ---------------------------------------------------------------------------
//  * 质心跨度接近 0（所有质心重合）：直接做叶子，避免无限递归；
//  * 图元数 ≤ leafSize：叶子；
//  * 叶子内图元数可能略大于 leafSize（质心重合时），这是允许的；
//  * 空场景：nodes 为空，valid()=false，Scene 会回退到暴力遍历。
//
//  并列命中
//  ---------------------------------------------------------------------------
//  遍历顺序由“近子树优先”决定，与暴力遍历不同；为保证逐射线对照一致，
//  更新最近命中时统一使用 geometry.h 的 hitPrecedes（距离→材质→包围盒→类型）。
// ============================================================================

#pragma once

#include "rt/core.h"
#include "rt/geometry.h"

#include <algorithm>
#include <numeric>
#include <vector>

namespace rt {

// ---------------------------------------------------------------------------
//  BVH 节点
// ---------------------------------------------------------------------------
//  * 内部节点：count=0，left/right 为子节点下标；
//  * 叶子节点：count>0，[start,start+count) 是 indices 中的图元下标区间。
// ---------------------------------------------------------------------------
struct BvhNode {
  AABB bounds;      // 该节点覆盖的包围盒
  int left = -1;    // 内部节点左孩子
  int right = -1;   // 内部节点右孩子
  int start = 0;    // 叶子：indices 起始
  int count = 0;    // 叶子：图元数量；0 表示内部节点

  bool isLeaf() const { return count > 0; }
};

// ---------------------------------------------------------------------------
//  Bvh
// ---------------------------------------------------------------------------
struct Bvh {
  std::vector<BvhNode> nodes;
  std::vector<int> indices;  // 图元下标的重排数组（叶子区间引用它）

  bool valid() const { return !nodes.empty(); }
  size_t nodeCount() const { return nodes.size(); }

  // -------------------------------------------------------------------------
  //  build：构建整个 BVH
  // -------------------------------------------------------------------------
  //  参数：
  //    primitives —— 场景图元数组（只读）
  //    leafSize   —— 叶子最大图元数，默认 6（方案建议 4–8）
  //  结果：
  //    nodes[0] 为根；indices 为 0..n-1 的排列。
  // -------------------------------------------------------------------------
  void build(const std::vector<Primitive> &primitives, int leafSize = 6) {
    nodes.clear();
    indices.clear();

    const int n = static_cast<int>(primitives.size());
    if (n == 0) {
      return;
    }

    indices.resize(static_cast<size_t>(n));
    std::iota(indices.begin(), indices.end(), 0);

    // 完全二叉树叶节点数约为 n/leafSize，内部节点数略少；
    // 预分配 2n 足够避免大部分扩容。
    nodes.reserve(static_cast<size_t>(n) * 2);

    buildNode(primitives, 0, n, std::max(1, leafSize));
  }

  // -------------------------------------------------------------------------
  //  closestHit：最近命中
  // -------------------------------------------------------------------------
  //  使用显式栈而不是递归，避免深树爆栈；结构体保存节点的进入距离 tEnter，
  //  这样弹出时不必再次做 AABB 测试（父节点已经算过）。
  // -------------------------------------------------------------------------
  bool closestHit(const std::vector<Primitive> &primitives, const Ray &ray,
                  Hit &hit, TraceStats *stats = nullptr) const {
    if (nodes.empty()) {
      return false;
    }

    // 栈元素：节点下标 + 进入该节点包围盒的参数 t。
    struct StackEntry {
      int node;
      float tEnter;
    };
    StackEntry stack[128];
    int sp = 0;

    Hit best;
    bool found = false;
    float bestT = ray.tMax;

    // 根节点测试。
    float rootT = 0.0f;
    if (stats) {
      stats->aabbTests += 1;
    }
    if (!intersectAABB(nodes[0].bounds, ray, ray.tMin, bestT, &rootT)) {
      return false;
    }
    stack[sp++] = {0, rootT};

    while (sp > 0) {
      const StackEntry entry = stack[--sp];
      if (entry.tEnter > bestT) {
        // 该子树不可能提供更近的命中（上界已被更近的叶子收紧）。
        continue;
      }

      const BvhNode &node = nodes[static_cast<size_t>(entry.node)];
      if (stats) {
        stats->bvhNodeTests += 1;
      }

      if (node.isLeaf()) {
        // ---- 叶子：逐个图元精确求交 ----
        for (int i = 0; i < node.count; ++i) {
          const int primIndex = indices[static_cast<size_t>(node.start + i)];
          if (stats) {
            stats->primitiveTests += 1;
          }
          Hit candidate;
          if (!intersectPrimitive(primitives[static_cast<size_t>(primIndex)],
                                  ray, ray.tMin, bestT, candidate)) {
            continue;
          }
          candidate.primitive = primIndex;

          if (!found || hitPrecedes(candidate, best, primitives)) {
            best = candidate;
            bestT = best.t;
            found = true;
          }
        }
        continue;
      }

      // ---- 内部节点：先测试两个孩子的包围盒，再按近→远压栈 ----
      const BvhNode &left = nodes[static_cast<size_t>(node.left)];
      const BvhNode &right = nodes[static_cast<size_t>(node.right)];

      float tl = 0.0f;
      float tr = 0.0f;
      if (stats) {
        stats->aabbTests += 2;
      }
      const bool hitLeft =
          intersectAABB(left.bounds, ray, ray.tMin, bestT, &tl);
      const bool hitRight =
          intersectAABB(right.bounds, ray, ray.tMin, bestT, &tr);

      if (hitLeft && hitRight) {
        // 栈是后进先出：先把远的压进去，近的稍后压，从而先访问近的。
        if (tl <= tr) {
          stack[sp++] = {node.right, tr};
          stack[sp++] = {node.left, tl};
        } else {
          stack[sp++] = {node.left, tl};
          stack[sp++] = {node.right, tr};
        }
      } else if (hitLeft) {
        stack[sp++] = {node.left, tl};
      } else if (hitRight) {
        stack[sp++] = {node.right, tr};
      }
    }

    if (found) {
      hit = best;
      if (stats) {
        stats->hits += 1;
      }
    }
    return found;
  }

  // -------------------------------------------------------------------------
  //  occluded：任意遮挡
  // -------------------------------------------------------------------------
  //  与 closestHit 的区别：
  //    * 不维护最近距离，找到任意命中立即返回 true；
  //    * 不需要近子树优先（顺序不影响布尔结果）；
  //    * tMax 由调用者限定（阴影射线的长度）。
  // -------------------------------------------------------------------------
  bool occluded(const std::vector<Primitive> &primitives, const Ray &ray,
                float tMax, TraceStats *stats = nullptr) const {
    if (nodes.empty()) {
      return false;
    }

    struct StackEntry {
      int node;
      float tEnter;
    };
    StackEntry stack[128];
    int sp = 0;

    float rootT = 0.0f;
    if (stats) {
      stats->aabbTests += 1;
    }
    if (!intersectAABB(nodes[0].bounds, ray, ray.tMin, tMax, &rootT)) {
      return false;
    }
    stack[sp++] = {0, rootT};

    while (sp > 0) {
      const StackEntry entry = stack[--sp];
      if (entry.tEnter > tMax) {
        continue;
      }

      const BvhNode &node = nodes[static_cast<size_t>(entry.node)];
      if (stats) {
        stats->bvhNodeTests += 1;
      }

      if (node.isLeaf()) {
        for (int i = 0; i < node.count; ++i) {
          const int primIndex = indices[static_cast<size_t>(node.start + i)];
          if (stats) {
            stats->primitiveTests += 1;
          }
          Hit candidate;
          if (intersectPrimitive(primitives[static_cast<size_t>(primIndex)],
                                 ray, ray.tMin, tMax, candidate)) {
            return true;
          }
        }
        continue;
      }

      const BvhNode &left = nodes[static_cast<size_t>(node.left)];
      const BvhNode &right = nodes[static_cast<size_t>(node.right)];

      float tl = 0.0f;
      float tr = 0.0f;
      if (stats) {
        stats->aabbTests += 2;
      }
      const bool hitLeft =
          intersectAABB(left.bounds, ray, ray.tMin, tMax, &tl);
      const bool hitRight =
          intersectAABB(right.bounds, ray, ray.tMin, tMax, &tr);

      // 任意顺序压栈即可；先压右再压左只是习惯。
      if (hitRight) {
        stack[sp++] = {node.right, tr};
      }
      if (hitLeft) {
        stack[sp++] = {node.left, tl};
      }
    }
    return false;
  }

 private:
  // -------------------------------------------------------------------------
  //  buildNode：递归构建一个节点，返回节点下标
  // -------------------------------------------------------------------------
  //  [first, first+count) 是 indices 的当前区间。
  // -------------------------------------------------------------------------
  int buildNode(const std::vector<Primitive> &primitives, int first, int count,
                int leafSize) {
    const int nodeIndex = static_cast<int>(nodes.size());
    nodes.push_back(BvhNode());

    // 计算整体包围盒与质心包围盒。
    AABB bounds;
    AABB centroidBounds;
    for (int i = 0; i < count; ++i) {
      const Primitive &p =
          primitives[static_cast<size_t>(indices[static_cast<size_t>(first + i)])];
      bounds.expand(p.bounds);
      centroidBounds.expand(p.centroid);
    }
    nodes[static_cast<size_t>(nodeIndex)].bounds = bounds;

    // 叶子条件。
    if (count <= leafSize) {
      nodes[static_cast<size_t>(nodeIndex)].start = first;
      nodes[static_cast<size_t>(nodeIndex)].count = count;
      return nodeIndex;
    }

    // 选择质心跨度最大的轴。
    const glm::vec3 extent = centroidBounds.extent();
    int axis = 0;
    if (extent.y > extent[axis]) {
      axis = 1;
    }
    if (extent.z > extent[axis]) {
      axis = 2;
    }

    // 所有质心重合：无法用质心中位数分割，直接做叶子（可能大于 leafSize）。
    if (extent[axis] <= 1e-9f) {
      nodes[static_cast<size_t>(nodeIndex)].start = first;
      nodes[static_cast<size_t>(nodeIndex)].count = count;
      return nodeIndex;
    }

    // nth_element 把中位数放到 mid：左半 ≤ 中位、右半 ≥ 中位，平均 O(n)。
    const int mid = count / 2;
    std::nth_element(
        indices.begin() + first, indices.begin() + first + mid,
        indices.begin() + first + count,
        [&primitives, axis](int a, int b) {
          return primitives[static_cast<size_t>(a)].centroid[axis] <
                 primitives[static_cast<size_t>(b)].centroid[axis];
        });

    const int leftChild = buildNode(primitives, first, mid, leafSize);
    const int rightChild =
        buildNode(primitives, first + mid, count - mid, leafSize);

    // 递归可能导致 nodes 扩容；这里重新用下标写入，避免悬垂引用。
    nodes[static_cast<size_t>(nodeIndex)].left = leftChild;
    nodes[static_cast<size_t>(nodeIndex)].right = rightChild;
    return nodeIndex;
  }
};

}  // namespace rt
