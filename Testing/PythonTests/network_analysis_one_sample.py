import sys

import numpy as np
import scipy.stats
from shapeworks import utils
from shapeworks.network_analysis import (cluster_pvalues, minimum_cluster_size, one_sample_tvalues, particle_edges,
                                         sign_flips, signed_clusters)

success = True

SIDE = 24
INDEX = np.arange(SIDE * SIDE).reshape(SIDE, SIDE)


def grid_edges():
    tris = []
    for i in range(SIDE - 1):
        for j in range(SIDE - 1):
            tris.append([INDEX[i, j], INDEX[i + 1, j], INDEX[i, j + 1]])
            tris.append([INDEX[i + 1, j], INDEX[i + 1, j + 1], INDEX[i, j + 1]])
    return particle_edges(np.array(tris))


def smooth(field):
    f = field.reshape(SIDE, SIDE, -1)
    for _ in range(3):
        f = (f + np.roll(f, 1, 0) + np.roll(f, -1, 0) + np.roll(f, 1, 1) + np.roll(f, -1, 1)) / 5
    return f.reshape(SIDE * SIDE, -1)


def tvaluesTest():
    data = np.random.default_rng(0).normal(size=(40, 9))
    signs = sign_flips(9, 100)
    tvalues = one_sample_tvalues(data, signs)
    return all(np.allclose(tvalues[:, k], scipy.stats.ttest_1samp(data * signs[k], 0, axis=1).statistic)
               for k in (0, 5, 99)) and (signs[0] == 1).all()


def signFlipsTest():
    signs = sign_flips(5, 1000)
    return signs.shape == (32, 5) and len({tuple(r) for r in signs}) == 32 and (signs[0] == 1).all()


def signedClustersTest():
    # a positive block next to a negative block must stay two clusters
    tvalues = np.zeros(SIDE * SIDE)
    tvalues[INDEX[2:6, 2:6].ravel()] = 3
    tvalues[INDEX[2:6, 6:9].ravel()] = -3
    labels, sizes, signs = signed_clusters(tvalues, 2, grid_edges())
    return sorted(zip(sizes.tolist(), signs.tolist())) == [(12, -1), (16, 1)]


def clusterInferenceTest():
    # a loss patch and a gain patch are found with the right signs, and noise alone finds nothing
    rng = np.random.default_rng(1)
    edges = grid_edges()
    effect = np.zeros(SIDE * SIDE)
    effect[INDEX[2:10, 2:10].ravel()] = -0.8
    effect[INDEX[14:22, 14:22].ravel()] = 0.8
    results = []
    for shift in (effect, np.zeros_like(effect)):
        data = smooth(rng.normal(size=(SIDE * SIDE, 10))) + shift[:, None]
        threshold = scipy.stats.t.ppf(0.95, 9)
        signs = sign_flips(10, 2000)
        tvalues = one_sample_tvalues(data, signs)
        max_sizes = [max(signed_clusters(tvalues[:, k], threshold, edges)[1], default=0) for k in range(len(signs))]
        labels, sizes, cluster_signs = signed_clusters(tvalues[:, 0], threshold, edges)
        pvalues = cluster_pvalues(sizes, max_sizes)
        results.append(sorted(cluster_signs[pvalues <= 0.05].tolist()))
        if shift is effect and minimum_cluster_size(max_sizes, 0.05) > min(sizes[pvalues <= 0.05]):
            return False
    return results == [[-1, 1], []]


success &= utils.test(tvaluesTest)
success &= utils.test(signFlipsTest)
success &= utils.test(signedClustersTest)
success &= utils.test(clusterInferenceTest)

sys.exit(not success)
