"""Generate real deterministic ONNX fixtures in a manual native build; never infer here."""
import argparse
import json
from pathlib import Path
import numpy as np
import onnx
from onnx import TensorProto, helper, numpy_helper


def projection(batch='agents', width=2, actions=3, nan=False, extra_input=False, extra_output=False,
               inverted=False):
    weights = np.zeros((width, actions), dtype=np.float32)
    weights[0, 1] = 2
    weights[1, 1] = -1
    if actions > 2:
        weights[0, 2] = -1
        weights[1, 2] = 2
    if nan:
        weights[:] = np.nan
    if inverted:
        weights = -weights
    inputs = [helper.make_tensor_value_info('observations', TensorProto.FLOAT, [batch, width])]
    if extra_input:
        inputs.append(helper.make_tensor_value_info('unused', TensorProto.FLOAT, [batch, width]))
    outputs = [helper.make_tensor_value_info('scores', TensorProto.FLOAT, [batch, actions])]
    nodes = [helper.make_node('MatMul', ['observations', 'weights'], ['projection']),
             helper.make_node('Add', ['projection', 'bias'], ['preactivation'])]
    nodes.append(helper.make_node('Identity' if nan else 'Relu', ['preactivation'], ['scores']))
    if extra_output:
        outputs.append(helper.make_tensor_value_info('another', TensorProto.FLOAT, [batch, actions]))
        nodes.append(helper.make_node('Identity', ['scores'], ['another']))
    return helper.make_graph(nodes, 'actual-policy', inputs, outputs,
                             [numpy_helper.from_array(weights, 'weights'),
                              numpy_helper.from_array(np.zeros(actions, dtype=np.float32), 'bias')])


def generate(directory):
    directory.mkdir(parents=True, exist_ok=True)
    graphs = {'valid':projection(), 'fixed-batch':projection(batch=2),
              'wrong-width':projection(width=3), 'wrong-actions':projection(actions=2),
              'nan-scores':projection(nan=True), 'two-inputs':projection(extra_input=True),
              'two-outputs':projection(extra_output=True)}
    graphs['valid-inverted'] = projection(inverted=True)
    graphs['input-int64'] = helper.make_graph(
        [helper.make_node('Identity', ['observations'], ['scores'])], 'integer-policy',
        [helper.make_tensor_value_info('observations', TensorProto.INT64, ['agents', 2])],
        [helper.make_tensor_value_info('scores', TensorProto.INT64, ['agents', 2])])
    graphs['output-vector'] = helper.make_graph(
        [helper.make_node('ReduceSum', ['observations', 'axes'], ['scores'], keepdims=0)],
        'vector-policy', [helper.make_tensor_value_info('observations', TensorProto.FLOAT, ['agents', 2])],
        [helper.make_tensor_value_info('scores', TensorProto.FLOAT, ['agents'])],
        [numpy_helper.from_array(np.array([1], dtype=np.int64), 'axes')])
    graphs['run-error'] = helper.make_graph(
        [helper.make_node('Reshape', ['observations', 'shape'], ['scores'])], 'runtime-error',
        [helper.make_tensor_value_info('observations', TensorProto.FLOAT, ['agents', 2])],
        [helper.make_tensor_value_info('scores', TensorProto.FLOAT, ['output_agents', 3])],
        [numpy_helper.from_array(np.array([-1, 3], dtype=np.int64), 'shape')])
    for name, graph in graphs.items():
        model = helper.make_model(graph, producer_name='nexora-native-policy-fixture',
                                  opset_imports=[helper.make_opsetid('', 18)])
        model.ir_version = 10
        onnx.checker.check_model(model)
        (directory / f'{name}.onnx').write_bytes(model.SerializeToString(deterministic=True))
    (directory / 'manifest.json').write_text(json.dumps(dict(ir_version=10, opset=18,
        models=sorted(graphs), inference_executed=False), sort_keys=True) + '\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--output', type=Path, required=True)
    generate(parser.parse_args().output)
