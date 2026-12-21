// ============================================================================
//  rt/bvh.h  —— BVH 构建与遍历（步骤 7、17、18）
// ============================================================================
//  模块职责
//  ---------------------------------------------------------------------------
//  1. 为每个图元（球/三角形）的包围盒与质心建立层次包围盒；
//  2. 默认按“质心跨度最大的轴”做中位数分割，可选 16 桶 SAH 分割；
//  3. closestHit：近子树优先遍历，动态收紧最近命中上界；
//  4. occluded：任意命中即返回 true，可提前退出；支持旧固定顺序和近端优先；
//  5. 统计 AABB 测试次数、节点访问次数、图元测试次数及建树统计。
//
//  步骤 17/18 扩展
//  ---------------------------------------------------------------------------
//  * occluded 的最后一个参数（默认 true）选择近端优先；false 保留旧的固定
//    左右压栈顺序，用于同批射线对照。
//  * BvhSplitMode::Sah 用 16 个桶、三轴扫描；代价模型为
//        Ct + Ci·(SL·NL + SR·NR) / SP
//    并与叶子代价 Ci·N 比较。退化输入退回中位数或直接成叶。
//  * 构建深度上限 kMaxBuildDepth；遍历使用固定容量栈，容量与深度上限
//    共同保证不会越界。所有图元在叶子中各出现一次。
//
//  退化处理
//  ---------------------------------------------------------------------------
//  * 质心跨度接近 0（所有质心重合）：直接做叶子，避免无限递归；
//  * 图元数 ≤ leafSize：叶子；
//  * 叶子内图元数可能略大于 leafSize（质心重合或 SAH 认为叶子更便宜时）；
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
#include <array>
#include <numeric>
#include <string>
#include <vector>

namespace rt {

// ---------------------------------------------------------------------------
//  BVH 构建策略
// ---------------------------------------------------------------------------
enum class BvhSplitMode : int {
  Median = 0,
  Sah = 1,
};

// ---------------------------------------------------------------------------
//  建树统计（步骤 18 验收）
// ---------------------------------------------------------------------------
struct BvhInfo {
  BvhSplitMode splitMode = BvhSplitMode::Median;
  int leafSize = 6;
  int primitiveCount = 0;
  int maxDepth = 0;
  int leafCount = 0;
  int internalCount = 0;
  int maxLeafPrimitives = 0;
  long long leafPrimitiveSum = 0;
  bool sahUsed = false;

  double averageLeafSize() const {
    return leafCount > 0
               ? static_cast<double>(leafPrimitiveSum) /
                     static_cast<double>(leafCount)
               : 0.0;
  }
};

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
  // 固定遍历栈容量。构建深度上限为 64；中位数回退每次至少二分区间，
  // 实际最大深度远小于 256（20 万级图元约 60–80），留足安全余量。
  static constexpr int kMaxBuildDepth = 64;
  static constexpr int kTraversalStackCapacity = 256;

  std::vector<BvhNode> nodes;
  std::vector<int> indices;  // 图元下标的重排数组（叶子区间引用它）
  BvhInfo info;

  bool valid() const { return !nodes.empty(); }
  size_t nodeCount() const { return nodes.size(); }
  int maxTreeDepth() const { return info.maxDepth; }
  int leafCount() const { return info.leafCount; }
  double averageLeafSize() const { return info.averageLeafSize(); }
  int traversalStackCapacity() const { return kTraversalStackCapacity; }

  // -------------------------------------------------------------------------
  //  build：构建整个 BVH
  // -------------------------------------------------------------------------
  //  参数：
  //    primitives —— 场景图元数组（只读）
  //    leafSize   —— 叶子图元阈值，默认 6
  //    mode       —— Median（默认）或 Sah（步骤 18）
  //  结果：
  //    nodes[0] 为根；indices 为 0..n-1 的排列。
  // -------------------------------------------------------------------------
  void build(const std::vector<Primitive> &primitives, int leafSize = 6,
             BvhSplitMode mode = BvhSplitMode::Median) {
    nodes.clear();
    indices.clear();
    info = BvhInfo();
    info.splitMode = mode;
    info.leafSize = std::max(1, leafSize);
    info.primitiveCount = static_cast<int>(primitives.size());

    const int n = static_cast<int>(primitives.size());
    if (n == 0) {
      return;
    }

    indices.resize(static_cast<size_t>(n));
    std::iota(indices.begin(), indices.end(), 0);

    // 完全二叉树叶节点数约为 n/leafSize，内部节点数略少；
    // 预分配 2n 足够避免大部分扩容。
    nodes.reserve(static_cast<size_t>(n) * 2);

    buildNode(primitives, 0, n, info.leafSize, 0, mode);
    // 深度上限 + 二分回退保证 maxDepth 远小于固定遍历栈容量；
    // validate() 会再次检查实际深度与容量，见步骤 18 验收。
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
    StackEntry stack[kTraversalStackCapacity];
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
  //  occluded：任意遮挡（步骤 17 近端优先）
  // -------------------------------------------------------------------------
  //  与 closestHit 的区别：
  //    * 不维护最近距离，找到任意命中立即返回 true；
  //    * tMax 由调用者限定（阴影射线的长度）；
  //    * nearFirst=true：两侧 AABB 都命中时比较入口距离 tl/tr，先访问近侧；
  //      nearFirst=false：保留旧的固定顺序（先压右、后压左，实际先访问左）。
  //  两种顺序返回的布尔结果必须一致；近端优先只为更早遇到遮挡物。
  // -------------------------------------------------------------------------
  bool occluded(const std::vector<Primitive> &primitives, const Ray &ray,
                float tMax, TraceStats *stats = nullptr,
                bool nearFirst = true) const {
    if (nodes.empty()) {
      return false;
    }

    struct StackEntry {
      int node;
      float tEnter;
    };
    StackEntry stack[kTraversalStackCapacity];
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

      if (hitLeft && hitRight) {
        if (nearFirst) {
          // 栈是 LIFO：先压远侧，再压近侧。
          if (tl <= tr) {
            stack[sp++] = {node.right, tr};
            stack[sp++] = {node.left, tl};
          } else {
            stack[sp++] = {node.left, tl};
            stack[sp++] = {node.right, tr};
          }
        } else {
          // 旧顺序：固定先压右、再压左，因此左孩子总被先访问。
          stack[sp++] = {node.right, tr};
          stack[sp++] = {node.left, tl};
        }
      } else if (hitLeft) {
        stack[sp++] = {node.left, tl};
      } else if (hitRight) {
        stack[sp++] = {node.right, tr};
      }
    }
    return false;
  }

  // -------------------------------------------------------------------------
  //  validate：结构检查（步骤 18 验收）
  // -------------------------------------------------------------------------
  //  检查：节点/child 索引合法且无环；每个图元恰好在叶子中出现一次；
  //  每个叶子/子包围盒被父盒包含；实际深度不超过固定遍历栈容量。
  //  返回 false 时 error 写入第一个失败原因。
  bool validate(const std::vector<Primitive> &primitives,
                std::string *error = nullptr) const {
    auto fail = [&](const std::string &message) {
      if (error) {
        *error = message;
      }
      return false;
    };
    if (!valid()) {
      return fail("empty BVH");
    }
    if (indices.size() != primitives.size()) {
      return fail("indices.size() differs from primitives.size()");
    }

    std::vector<unsigned char> nodeSeen(nodes.size(), 0);
    std::vector<unsigned char> primitiveSeen(primitives.size(), 0);
    struct Item {
      int node;
      int depth;
    };
    std::vector<Item> stack;
    stack.push_back({0, 0});
    int countedLeaves = 0;
    int countedInternals = 0;
    int actualMaxDepth = -1;
    size_t visitedNodes = 0;

    while (!stack.empty()) {
      const Item item = stack.back();
      stack.pop_back();
      if (item.node < 0 || item.node >= static_cast<int>(nodes.size())) {
        return fail("child node index out of range");
      }
      if (item.depth + 1 > kTraversalStackCapacity) {
        return fail("tree depth exceeds fixed traversal stack capacity");
      }
      if (nodeSeen[static_cast<size_t>(item.node)]) {
        return fail("cycle or shared child in BVH");
      }
      nodeSeen[static_cast<size_t>(item.node)] = 1;
      ++visitedNodes;
      const BvhNode &node = nodes[static_cast<size_t>(item.node)];

      if (node.isLeaf()) {
        ++countedLeaves;
        actualMaxDepth = std::max(actualMaxDepth, item.depth);
        if (node.start < 0 ||
            node.start + node.count > static_cast<int>(indices.size())) {
          return fail("leaf index range out of range");
        }
        for (int i = 0; i < node.count; ++i) {
          const int primitiveIndex =
              indices[static_cast<size_t>(node.start + i)];
          if (primitiveIndex < 0 ||
              primitiveIndex >= static_cast<int>(primitives.size())) {
            return fail("primitive index out of range");
          }
          if (primitiveSeen[static_cast<size_t>(primitiveIndex)]) {
            return fail("primitive appears more than once");
          }
          primitiveSeen[static_cast<size_t>(primitiveIndex)] = 1;
          if (!containsBounds(
                  node.bounds,
                  primitives[static_cast<size_t>(primitiveIndex)].bounds)) {
            return fail("leaf bounds do not contain a primitive");
          }
        }
        continue;
      }

      ++countedInternals;
      if (node.count != 0) {
        return fail("internal node has nonzero count");
      }
      if (node.left < 0 || node.right < 0) {
        return fail("internal node has missing child");
      }
      const BvhNode &left = nodes[static_cast<size_t>(node.left)];
      const BvhNode &right = nodes[static_cast<size_t>(node.right)];
      if (!containsBounds(node.bounds, left.bounds) ||
          !containsBounds(node.bounds, right.bounds)) {
        return fail("parent bounds do not contain child bounds");
      }
      stack.push_back({node.left, item.depth + 1});
      stack.push_back({node.right, item.depth + 1});
    }

    if (visitedNodes != nodes.size()) {
      return fail("unreachable BVH nodes");
    }
    for (size_t i = 0; i < primitiveSeen.size(); ++i) {
      if (!primitiveSeen[i]) {
        return fail("primitive missing from BVH leaves");
      }
    }
    if (countedLeaves != info.leafCount ||
        countedInternals != info.internalCount) {
      return fail("tree statistics do not match node counts");
    }
    if (actualMaxDepth != info.maxDepth) {
      return fail("stored max depth does not match tree");
    }
    if (actualMaxDepth + 1 > kTraversalStackCapacity) {
      return fail("max depth exceeds traversal stack capacity");
    }
    return true;
  }

 private:
  static constexpr int kSahBuckets = 16;
  static constexpr int kSahMaxLeafFactor = 4;  // SAH 叶子最多放宽到 4×leafSize
  static constexpr float kSahTraversalCost = 1.0f;
  static constexpr float kSahIntersectionCost = 1.0f;

  enum class SahChoice {
    Split,
    Leaf,
    Fallback,
  };

  struct SahBucket {
    int count = 0;
    AABB bounds;
  };

  // AABB 包含判定（允许极小浮点误差），用于 validate()。
  static bool containsBounds(const AABB &outer, const AABB &inner,
                             float eps = 1e-3f) {
    if (!outer.valid() || !inner.valid()) {
      return !inner.valid();
    }
    return outer.min.x <= inner.min.x + eps &&
           outer.min.y <= inner.min.y + eps &&
           outer.min.z <= inner.min.z + eps &&
           outer.max.x >= inner.max.x - eps &&
           outer.max.y >= inner.max.y - eps &&
           outer.max.z >= inner.max.z - eps;
  }

  int makeLeaf(int nodeIndex, int first, int count, int depth) {
    BvhNode &node = nodes[static_cast<size_t>(nodeIndex)];
    node.start = first;
    node.count = count;
    node.left = -1;
    node.right = -1;
    ++info.leafCount;
    info.leafPrimitiveSum += count;
    info.maxLeafPrimitives = std::max(info.maxLeafPrimitives, count);
    info.maxDepth = std::max(info.maxDepth, depth);
    return nodeIndex;
  }

  // 16 桶 SAH 选择。返回 Split 时 mid 是左右区间的分界下标；
  // 返回 Leaf 时调用者应直接成叶（SAH 判断叶子更便宜）。退化情况返回
  // Fallback，让调用者用中位数分割（或已无可分时成叶）。
  SahChoice chooseSahSplit(const std::vector<Primitive> &primitives,
                           int first, int count, int maxLeafCount,
                           const AABB &centroidBounds, float parentArea,
                           int &mid) {
    const glm::vec3 centroidExtent = centroidBounds.extent();
    const float eps = 1e-9f;
    float bestCost = std::numeric_limits<float>::infinity();
    int bestAxis = -1;
    int bestSplit = -1;

    for (int axis = 0; axis < 3; ++axis) {
      const float extent = centroidExtent[axis];
      if (extent <= eps) {
        continue;
      }
      const float cmin = centroidBounds.min[axis];
      std::array<SahBucket, kSahBuckets> buckets;
      for (int i = 0; i < count; ++i) {
        const Primitive &p = primitives[static_cast<size_t>(
            indices[static_cast<size_t>(first + i)])];
        const float t = (p.centroid[axis] - cmin) / extent;
        int bucket = static_cast<int>(std::floor(t * kSahBuckets));
        bucket = std::clamp(bucket, 0, kSahBuckets - 1);
        ++buckets[static_cast<size_t>(bucket)].count;
        buckets[static_cast<size_t>(bucket)].bounds.expand(p.bounds);
      }

      // 从右到左的后缀：桶 i..15 的图元数和包围盒并集。
      std::array<int, kSahBuckets> rightCount{};
      std::array<AABB, kSahBuckets> rightBounds;
      int suffixCount = 0;
      AABB suffixBounds;
      for (int i = kSahBuckets - 1; i >= 0; --i) {
        suffixCount += buckets[static_cast<size_t>(i)].count;
        suffixBounds.expand(buckets[static_cast<size_t>(i)].bounds);
        rightCount[static_cast<size_t>(i)] = suffixCount;
        rightBounds[static_cast<size_t>(i)] = suffixBounds;
      }

      // 从左到右扫描非空切分。空桶和空分区跳过。
      AABB leftBounds;
      int leftCount = 0;
      for (int split = 0; split < kSahBuckets - 1; ++split) {
        leftCount += buckets[static_cast<size_t>(split)].count;
        leftBounds.expand(buckets[static_cast<size_t>(split)].bounds);
        const int rc = rightCount[static_cast<size_t>(split + 1)];
        if (leftCount == 0 || rc == 0) {
          continue;
        }
        const float cost =
            kSahTraversalCost +
            kSahIntersectionCost *
                (leftBounds.surfaceArea() * static_cast<float>(leftCount) +
                 rightBounds[static_cast<size_t>(split + 1)].surfaceArea() *
                     static_cast<float>(rc)) /
                parentArea;
        if (cost < bestCost) {
          bestCost = cost;
          bestAxis = axis;
          bestSplit = split;
        }
      }
    }

    if (bestAxis < 0) {
      return SahChoice::Fallback;  // 没有合法非空切分
    }
    const float leafCost = kSahIntersectionCost * static_cast<float>(count);
    // 叶子上限：SAH 允许把叶子放宽到有限倍数，但超过上限时即使叶子代价
    // 更低也必须继续切分，防止退化节点把大量图元堆成一个叶子。
    if (!(bestCost < leafCost) && count <= maxLeafCount) {
      return SahChoice::Leaf;
    }

    // 按桶号把图元分区到左右两侧；必须得到非空且小于 count 的区间。
    const float extent = centroidExtent[bestAxis];
    const float cmin = centroidBounds.min[bestAxis];
    auto inLeft = [&](int primitiveIndex) {
      const float c = primitives[static_cast<size_t>(primitiveIndex)]
                          .centroid[bestAxis];
      const float t = (c - cmin) / extent;
      int bucket = static_cast<int>(std::floor(t * kSahBuckets));
      bucket = std::clamp(bucket, 0, kSahBuckets - 1);
      return bucket <= bestSplit;
    };
    auto middle = std::partition(indices.begin() + first,
                                 indices.begin() + first + count, inLeft);
    const int leftActual =
        static_cast<int>(middle - (indices.begin() + first));
    if (leftActual <= 0 || leftActual >= count) {
      return SahChoice::Fallback;
    }
    mid = first + leftActual;
    return SahChoice::Split;
  }

  // -------------------------------------------------------------------------
  //  buildNode：递归构建一个节点，返回节点下标
  // -------------------------------------------------------------------------
  //  [first, first+count) 是 indices 的当前区间。
  // -------------------------------------------------------------------------
  int buildNode(const std::vector<Primitive> &primitives, int first, int count,
                int leafSize, int depth, BvhSplitMode mode) {
    const int nodeIndex = static_cast<int>(nodes.size());
    nodes.push_back(BvhNode());

    // 计算整体包围盒与质心包围盒。
    AABB bounds;
    AABB centroidBounds;
    for (int i = 0; i < count; ++i) {
      const Primitive &p = primitives[static_cast<size_t>(
          indices[static_cast<size_t>(first + i)])];
      bounds.expand(p.bounds);
      centroidBounds.expand(p.centroid);
    }
    nodes[static_cast<size_t>(nodeIndex)].bounds = bounds;

    // 叶子条件：叶子上限、深度保护、质心无跨度。
    if (count <= leafSize || depth >= kMaxBuildDepth) {
      return makeLeaf(nodeIndex, first, count, depth);
    }
    const glm::vec3 extent = centroidBounds.extent();
    int axis = 0;
    if (extent.y > extent[axis]) {
      axis = 1;
    }
    if (extent.z > extent[axis]) {
      axis = 2;
    }
    if (extent[axis] <= 1e-9f) {
      return makeLeaf(nodeIndex, first, count, depth);
    }

    int mid = -1;
    bool haveSplit = false;
    if (mode == BvhSplitMode::Sah && depth < kMaxBuildDepth) {
      const float parentArea = bounds.surfaceArea();
      if (std::isfinite(parentArea) && parentArea > 1e-12f) {
        const int maxLeafCount =
            std::max(leafSize, leafSize * kSahMaxLeafFactor);
        const SahChoice choice = chooseSahSplit(
            primitives, first, count, maxLeafCount, centroidBounds, parentArea,
            mid);
        if (choice == SahChoice::Leaf) {
          return makeLeaf(nodeIndex, first, count, depth);
        }
        if (choice == SahChoice::Split && mid > first &&
            mid < first + count) {
          haveSplit = true;
          info.sahUsed = true;
        }
      }
    }

    if (!haveSplit) {
      // 中位数回退/默认路径：nth_element 把中位数放到 mid。
      const int offset = count / 2;
      std::nth_element(
          indices.begin() + first, indices.begin() + first + offset,
          indices.begin() + first + count,
          [&primitives, axis](int a, int b) {
            return primitives[static_cast<size_t>(a)].centroid[axis] <
                   primitives[static_cast<size_t>(b)].centroid[axis];
          });
      mid = first + offset;
    }

    const int leftChild =
        buildNode(primitives, first, mid - first, leafSize, depth + 1, mode);
    const int rightChild = buildNode(primitives, mid, first + count - mid,
                                     leafSize, depth + 1, mode);

    // 递归可能导致 nodes 扩容；这里重新用下标写入，避免悬垂引用。
    nodes[static_cast<size_t>(nodeIndex)].left = leftChild;
    nodes[static_cast<size_t>(nodeIndex)].right = rightChild;
    ++info.internalCount;
    return nodeIndex;
  }
};

}  // namespace rt
