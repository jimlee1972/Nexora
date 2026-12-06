#!/usr/bin/env python3
"""Bounded deterministic direct-member replication header generation from canonical Clang metadata."""
from __future__ import annotations
import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import tempfile

MAX_INPUT=1024*1024
MAX_OUTPUT=4*1024*1024
KEYWORDS=set(('alignas alignof and and_eq asm atomic_cancel atomic_commit atomic_noexcept auto bitand bitor bool break case catch char char8_t char16_t char32_t class compl concept const consteval constexpr constinit const_cast continue co_await co_return co_yield decltype default delete do double dynamic_cast else enum explicit export extern false float for friend goto if inline int long mutable namespace new noexcept not not_eq nullptr operator or or_eq private protected public reflexpr register reinterpret_cast requires return short signed sizeof static static_assert static_cast struct switch synchronized template this thread_local throw true try typedef typeid typename union unsigned using virtual void volatile wchar_t while xor xor_eq').split())
TYPES={'int64_t':'signed','std::int64_t':'signed','uint64_t':'unsigned','std::uint64_t':'unsigned','std::vector<std::byte>':'bytes','float':'float32','double':'float64','std::array<float,3>':'float32x3','bool':'boolean','std::string':'utf8'}

def need(ok,message):
    if not ok:raise ValueError(message)

def exact(value,required,optional=()):
    need(type(value) is dict and set(required)<=set(value) and set(value)<=set(required)|set(optional),'invalid object keys')

def integer(value,low,high):
    need(type(value) is int and low<=value<=high,'integer outside bounds')
    return value

def identifier(value):
    need(type(value) is str and re.fullmatch(r'[A-Za-z][A-Za-z0-9_]{0,63}',value) and '__' not in value and value not in KEYWORDS,'invalid C++ identifier')
    return value

def qualified(value):
    need(type(value) is str and len(value)<=256,'invalid qualified C++ type')
    parts=value.removeprefix('::').split('::')
    for part in parts:identifier(part)
    return '::'+'::'.join(parts)

def boolean(value):
    need(type(value) is bool,'boolean required')
    return value

def canonical(value):return (json.dumps(value,sort_keys=True,separators=(',',':'),ensure_ascii=True)+'\n').encode('ascii')

def normalize(metadata,bindings):
    exact(metadata,('schema_version','generator','types'))
    need(type(metadata['schema_version']) is int and metadata['schema_version']==1 and metadata['generator']=='nexora-clang-ast-v1','unsupported reflection format')
    need(type(metadata['types']) is list and len(metadata['types'])<=256,'unbounded reflection records')
    records={}
    for record in metadata['types']:
        exact(record,('name','fields'));name=record['name'];qualified(name)
        need(name not in records and type(record['fields']) is list and 0<len(record['fields'])<=256,'duplicate or unbounded reflection record')
        members={}
        for field in record['fields']:
            exact(field,('name','type'));member=identifier(field['name'])
            need(member not in members and type(field['type']) is str and len(field['type'])<=256,'invalid reflection field')
            members[member]=re.sub(r'\s+','',field['type'])
        records[name]=members
    exact(bindings,('schema_version','header','codecs'),('rpc_registry',))
    need(type(bindings['schema_version']) is int and bindings['schema_version']==1,'unsupported binding format')
    header=bindings['header']
    need(type(header) is str and len(header)<=256 and re.fullmatch(r'[A-Za-z0-9_./-]+',header) and not header.startswith('/') and all(part not in ('','.','..') for part in header.split('/')) and PurePosixPath(header).suffix in ('.h','.hpp'),'invalid relative include path')
    need(type(bindings['codecs']) is list and 0<len(bindings['codecs'])<=16,'unbounded codec count')
    output=[];symbols=set();schema_ids=set();bound_records=set()
    for codec in bindings['codecs']:
        exact(codec,('name','type','cpp_type','schema_id','version','kind','fields'),('reserved_field_ids',))
        name=identifier(codec['name']);need(name.endswith('Codec'),'generated symbol must end in Codec');record=codec['type'];cpp=qualified(codec['cpp_type'])
        need(type(record) is str and record in records and record not in bound_records and name not in symbols,'duplicate or unknown bound type')
        schema_id=integer(codec['schema_id'],1,0xffffffff);version=integer(codec['version'],1,0xffff)
        need(schema_id not in schema_ids and codec['kind'] in ('state','event'),'duplicate schema or unsupported kind')
        need(type(codec['fields']) is list and 0<len(codec['fields'])<=256,'unbounded binding fields')
        reserved=codec.get('reserved_field_ids',[]);need(type(reserved) is list and len(reserved)<=256,'unbounded retired IDs')
        retired=[integer(v,1,65535) for v in reserved];need(len(set(retired))==len(retired),'duplicate retired IDs')
        fields=[];ids=set();members=set()
        for field in codec['fields']:
            exact(field,('member','id','wire','compatibility'),('owner_only','initial_only','quantization','maximum_bytes','floating_quantization'))
            member=identifier(field['member']);identity=integer(field['id'],1,65535)
            need(member in records[record] and member not in members and identity not in ids and identity not in retired,'unknown/duplicate member or live/retired ID')
            wire=field['wire'];need(type(wire) is str and wire in ('signed','unsigned','bytes','float32','float64','float32x3','boolean','utf8') and TYPES.get(records[record][member])==wire,'unsupported or mismatched reflected type')
            compatibility=field['compatibility'];need(compatibility in ('required','optional'),'unsupported compatibility')
            owner=boolean(field.get('owner_only',False));initial=boolean(field.get('initial_only',False))
            need(not owner or compatibility=='optional','OwnerOnly must be optional')
            need(codec['kind']=='state' or not(owner or initial),'event field policy requires explicit host authorization')
            quant=field.get('quantization')
            if 'quantization' in field:
                exact(quant,('minimum','maximum','bits'))
                minimum=integer(quant['minimum'],-(1<<63),(1<<63)-1);maximum=integer(quant['maximum'],-(1<<63),(1<<63)-1);bits=integer(quant['bits'],1,63)
                need(wire in ('signed','unsigned') and minimum<=maximum and (wire!='unsigned' or minimum>=0),'invalid integer quantization')
                quant=dict(minimum=minimum,maximum=maximum,bits=bits)
            floating_quantization=None
            if 'floating_quantization' in field:
                need(wire in ('float32','float64','float32x3'),'floating quantization requires floating type')
                floating_quantization=field['floating_quantization'];exact(floating_quantization,('minimum','maximum','bits'))
                precision=53 if wire=='float64' else 24;limit=1<<precision
                minimum=integer(floating_quantization['minimum'],-limit,limit);maximum=integer(floating_quantization['maximum'],-limit,limit);bits=integer(floating_quantization['bits'],1,precision)
                need(minimum<=maximum,'invalid floating interval')
                floating_quantization=dict(minimum=minimum,maximum=maximum,bits=bits)
            maximum_bytes=0
            if wire in ('bytes','utf8'):maximum_bytes=integer(field.get('maximum_bytes'),0,65536)
            else:need('maximum_bytes' not in field,'byte bound on numeric field')
            normalized_field=dict(member=member,id=identity,wire=wire,compatibility=compatibility,owner_only=owner,initial_only=initial,quantization=quant,maximum_bytes=maximum_bytes)
            if floating_quantization is not None:normalized_field['floating_quantization']=floating_quantization
            fields.append(normalized_field)
            ids.add(identity);members.add(member)
        need(members==set(records[record]),'every reflected field needs an explicit binding')
        output.append(dict(name=name,type=record,cpp_type=cpp,schema_id=schema_id,version=version,kind=codec['kind'],fields=sorted(fields,key=lambda f:f['id']),reserved_field_ids=sorted(retired)))
        symbols.add(name);schema_ids.add(schema_id);bound_records.add(record)
    model=dict(schema_version=1,generator='nexora-replication-codegen-v1',header=header,codecs=sorted(output,key=lambda c:c['name']))
    # Keep unopted models and emitted legacy headers byte-for-byte unchanged.
    if 'rpc_registry' in bindings:
        rpc=bindings['rpc_registry'];exact(rpc,('name','binding_version','methods'))
        name=identifier(rpc['name']);need(name.endswith('RpcRegistry') and name not in symbols,'invalid RPC registry name')
        version=integer(rpc['binding_version'],1,0xffffffff)
        need(type(rpc['methods']) is list and 0<len(rpc['methods'])<=64,'unbounded RPC method count')
        codecs={c['name']:c for c in model['codecs']};methods=[];ids=set();names=set();total_fields=0
        for method in rpc['methods']:
            exact(method,('name','id','codec','direction','requires_ownership'))
            member=identifier(method['name']);identity=integer(method['id'],1,65535)
            need(member not in ('Methods','BindingVersion','Codec','Id','Direction','RequiresOwnership','ArgumentContract','Matches','Prepare','Decode',name) and member not in symbols and member not in names and identity not in ids,'duplicate or reserved RPC method')
            codec=method['codec'];need(type(codec) is str and codec in codecs and codecs[codec]['kind']=='event','RPC arguments require a selected event codec')
            direction=method['direction'];need(type(direction) is str and direction in ('client_to_server','server_to_client','both'),'invalid RPC direction')
            owner=boolean(method['requires_ownership'])
            total_fields+=len(codecs[codec]['fields']);need(total_fields<=1024,'unbounded RPC registry fields')
            # Bind the full typed codec contract, including byte/quantization semantics which
            # the generic Bytes schema hash cannot express. This is a consistency fence.
            descriptor=dict(generator='nexora-rpc-binding-v1',binding_version=version,header=header,codec=codecs[codec])
            contract=int.from_bytes(hashlib.sha256(canonical(descriptor)).digest()[:8],'little')
            need(contract!=0,'zero RPC argument contract; choose a new binding version')
            methods.append(dict(name=member,id=identity,codec=codec,direction=direction,requires_ownership=owner,argument_contract=contract))
            ids.add(identity);names.add(member)
        model['rpc_registry']=dict(name=name,binding_version=version,methods=sorted(methods,key=lambda m:m['id']))
    return model

def emit_rpc(rpc):
    directions={'client_to_server':'ClientToServer','server_to_client':'ServerToClient','both':'Both'}
    lines=[f'struct {rpc["name"]} final {{',f'static constexpr ::std::uint32_t BindingVersion = {rpc["binding_version"]}U;']
    for method in rpc['methods']:
        lines += [f'struct {method["name"]} final {{',f'using Codec = {method["codec"]};',
          f'static constexpr ::std::uint16_t Id = {method["id"]};',
          f'static constexpr ::nexora::network::RpcDirection Direction = ::nexora::network::RpcDirection::{directions[method["direction"]]};',
          f'static constexpr bool RequiresOwnership = {str(method["requires_ownership"]).lower()};',
          f'static constexpr ::std::uint64_t ArgumentContract = {method["argument_contract"]}ULL;',
          'static bool Matches(const ::nexora::network::RpcDispatchStream& stream) {',
          'const auto* method=stream.FindMethod(Id);const auto& schema=Codec::Schema();',
          'return method && method->direction==Direction && method->requires_ownership==RequiresOwnership && method->argument_contract==ArgumentContract && method->arguments.ID()==schema.ID() && method->arguments.Version()==schema.Version() && method->arguments.Hash()==schema.Hash();}',
          'static ::nexora::network::GeneratedCodecResult Prepare(const ::nexora::network::RpcDispatchStream& stream, ::nexora::network::NetworkEntityID target, const Codec::Value& source, ::nexora::network::RpcCall& output) {',
          'if(!stream.Epoch() || !source.id || !target.IsValid() || !Matches(stream)){return ::nexora::network::GeneratedCodecResult::InvalidValue;}',
          '::nexora::network::Snapshot arguments;const auto result=Codec::Encode(source,arguments);if(result!=::nexora::network::GeneratedCodecResult::None){return result;}',
          '::nexora::network::RpcCall staged{stream.Epoch(),source.id,stream.RegistryHash(),Id,target,::std::move(arguments)};',
          'static_assert(::std::is_nothrow_move_assignable_v<::nexora::network::RpcCall>);output=::std::move(staged);return ::nexora::network::GeneratedCodecResult::None;}',
          'static ::nexora::network::GeneratedCodecResult Decode(const ::nexora::network::RpcDispatchStream& stream, const ::nexora::network::RpcCall& source, Codec::Value& output) {',
          'if(!stream.Epoch() || source.epoch!=stream.Epoch() || !source.id || source.registry!=stream.RegistryHash() || source.method!=Id || !source.target.IsValid() || source.arguments.id!=source.id || !Matches(stream)){return ::nexora::network::GeneratedCodecResult::InvalidSnapshot;}',
          'return Codec::Decode(source.arguments,output);}', '};']
    lines += [f'static ::std::span<const ::nexora::network::RpcMethod> Methods() {{',
      f'static const ::std::array<::nexora::network::RpcMethod,{len(rpc["methods"])}> methods{{{{']
    for method in rpc['methods']:
        name=method['name'];lines.append('{'+f'{name}::Id,{name}::Direction,{name}::RequiresOwnership,{name}::ArgumentContract,{name}::Codec::Schema()'+'},')
    lines += ['}};return methods;}','};']
    return '\n'.join(lines)

def i64(value):
    return 'std::numeric_limits<std::int64_t>::min()' if value==-(1<<63) else 'std::int64_t{'+str(value)+'}'

def floating_options(q):return 'FloatingQuantization{'+i64(q['minimum'])+','+i64(q['maximum'])+','+str(q['bits'])+'}'

def emit_codec(codec,digest):
    fields=codec['fields'];name=codec['name'];n=len(fields);wire={'signed':'Signed','unsigned':'Unsigned','bytes':'Bytes','float32':'Bytes','float64':'Bytes','float32x3':'Bytes','boolean':'Bytes','utf8':'Bytes'}
    lines=[f'struct {name} final {{',f'using Type = {codec["cpp_type"]};',
      'static_assert(std::is_aggregate_v<Type> && std::is_nothrow_default_constructible_v<Type> && std::is_nothrow_move_assignable_v<Type>);',
      f'static constexpr GeneratedReplicationKind Kind = GeneratedReplicationKind::{codec["kind"].title()};',
      f'static constexpr std::string_view ContractHash = "{digest}";',
      f'static constexpr std::array<std::uint16_t,{n}> FieldIDs{{'+','.join(str(f['id']) for f in fields)+'};',
      f'static constexpr std::array<EntityViewFieldPolicy,{n}> Policies{{{{'+','.join('{'+str(f['id'])+','+str(f['owner_only']).lower()+','+str(f['initial_only']).lower()+'}' for f in fields)+'}};',
      'struct Value final { std::uint64_t id{}; Type value{};',
      f'std::array<bool,{n}> present = []{{std::array<bool,{n}> v{{}};v.fill(true);return v;}}();',
      'std::vector<SnapshotField> unknown; };',
      'static_assert(std::is_nothrow_move_assignable_v<Value>);',
      'static const ReplicationSchema& Schema() {',f'static const ReplicationSchema schema{{{codec["schema_id"]}U,{codec["version"]},{{']
    assertions=[]
    for f in fields:
        cpp={'signed':'std::int64_t','unsigned':'std::uint64_t','bytes':'std::vector<std::byte>','float32':'float','float64':'double','float32x3':'std::array<float,3>','boolean':'bool','utf8':'std::string'}[f['wire']]
        assertions.append(f'static_assert(std::is_member_object_pointer_v<decltype(&Type::{f["member"]})> && std::is_same_v<decltype(Type::{f["member"]}),{cpp}>);')
    lines[2:2]=assertions
    for f in fields:
        q=f['quantization'];quant='{}' if not q else 'Quantization{'+i64(q['minimum'])+','+i64(q['maximum'])+','+str(q['bits'])+'}'
        lines.append('{'+str(f['id'])+',WireType::'+wire[f['wire']]+',FieldCompatibility::'+f['compatibility'].title()+','+quant+',"'+f['member']+'"},')
    lines += ['}};return schema;}',
      'static GeneratedCodecResult Encode(const Value& source, Snapshot& output) {',
      'if(!source.id)return GeneratedCodecResult::InvalidValue;',
      '(void)Schema();std::size_t bytes=28,present=0;']
    for k,f in enumerate(fields):
        value='source.value.'+f['member'];q=f['quantization'];fq=f.get('floating_quantization')
        if f['compatibility']=='required':lines.append(f'if(!source.present[{k}])return GeneratedCodecResult::InvalidValue;')
        lines.append(f'if(source.present[{k}]){{++present;')
        if f['wire'] in ('bytes','utf8'):lines.append(f'if({value}.size()>{f["maximum_bytes"]}U)return GeneratedCodecResult::Capacity;')
        if f['wire']=='utf8':lines.append(f'if(!generated_detail::ValidUtf8({value}))return GeneratedCodecResult::InvalidValue;')
        if fq:
            lines += [f'const auto checked=ValidateFloatingQuantizedField(Schema(),{f["id"]},{floating_options(fq)},{value});',
                      'if(checked==QuantizedFieldError::OutOfRange)return GeneratedCodecResult::OutOfRange;',
                      'if(checked!=QuantizedFieldError::None)return GeneratedCodecResult::InvalidValue;']
        elif f['wire'].startswith('float'):lines.append(f'if(!generated_detail::Finite({value}))return GeneratedCodecResult::OutOfRange;')
        if q:
            checks=[]
            if f['wire']=='unsigned':
                if q['minimum']>0:checks.append(f'{value}<static_cast<std::uint64_t>({i64(q["minimum"])})')
                checks.append(f'{value}>static_cast<std::uint64_t>({i64(q["maximum"])})')
            else:
                if q['minimum']>-(1<<63):checks.append(f'{value}<{i64(q["minimum"])}')
                if q['maximum']<(1<<63)-1:checks.append(f'{value}>{i64(q["maximum"])}')
            if checks:lines.append('if('+"||".join(checks)+')return GeneratedCodecResult::OutOfRange;')
        if f['wire'] in ('bytes','utf8'):size=value+'.size()'
        elif f['wire']=='boolean':size='1U'
        elif fq:size=str(((fq['bits']+7)//8)*(3 if f['wire']=='float32x3' else 1))+'U'
        else:size=str((q['bits']+7)//8 if q else {'float32':4,'float64':8,'float32x3':12}.get(f['wire'],8))+'U'
        lines.append(f'if(!generated_detail::Charge(bytes,{size}))return GeneratedCodecResult::Capacity;}}')
    lines += ['if(!generated_detail::Foreign(source.unknown,FieldIDs,present,bytes))return GeneratedCodecResult::InvalidValue;',
      'Snapshot staged{source.id,{},{}};staged.fields.reserve(present);']
    for k,f in enumerate(fields):
        value='source.value.'+f['member'];q=f['quantization'];fq=f.get('floating_quantization');identity=f['id']
        lines.append(f'if(source.present[{k}]){{')
        if fq:
            lines += [f'SnapshotField field;const auto result=EncodeFloatingQuantizedField(Schema(),{identity},{floating_options(fq)},{value},field);',
                      'if(result==QuantizedFieldError::OutOfRange)return GeneratedCodecResult::OutOfRange;',
                      'if(result!=QuantizedFieldError::None)return GeneratedCodecResult::InvalidValue;staged.fields.push_back(std::move(field));']
        elif q:
            lines += [f'SnapshotField field;const auto result=EncodeQuantizedField(Schema(),{identity},static_cast<std::int64_t>({value}),field);',
                      'if(result!=QuantizedFieldError::None)return GeneratedCodecResult::InvalidValue;staged.fields.push_back(std::move(field));']
        elif f['wire']=='boolean':lines.append(f'staged.fields.push_back(generated_detail::Boolean({identity},{value}));')
        elif f['wire']=='utf8':lines.append(f'staged.fields.push_back(generated_detail::Utf8({identity},{value}));')
        elif f['wire'].startswith('float'):lines.append(f'staged.fields.push_back(generated_detail::Floating({identity},{value}));')
        elif f['wire']=='bytes':lines.append(f'staged.fields.push_back(SnapshotField{{{identity},WireType::Bytes,{value}}});')
        else:lines.append(f'staged.fields.push_back(generated_detail::Scalar({identity},WireType::{wire[f["wire"]]},static_cast<std::uint64_t>({value})));')
        lines.append('}')
    lines += ['staged.unknown_fields=source.unknown;output=std::move(staged);return GeneratedCodecResult::None;}',
      'static GeneratedCodecResult EncodeWire(const Value& source,std::vector<std::byte>& output){Snapshot snapshot;const auto result=Encode(source,snapshot);if(result!=GeneratedCodecResult::None)return result;auto bytes=EncodeSnapshot(Schema(),snapshot);if(bytes.empty())return GeneratedCodecResult::InvalidValue;output=std::move(bytes);return GeneratedCodecResult::None;}',
      'static GeneratedCodecResult Decode(const Snapshot& source,Value& output){const auto bound=generated_detail::SnapshotBounds(source);if(bound!=GeneratedCodecResult::None)return bound;auto bytes=EncodeSnapshot(Schema(),source);if(bytes.empty())return GeneratedCodecResult::InvalidSnapshot;return DecodeWire(bytes,output);}',
      'static GeneratedCodecResult DecodeWire(std::span<const std::byte> bytes,Value& output){const auto bound=generated_detail::WireBounds(Schema(),bytes);if(bound!=GeneratedCodecResult::None)return bound;Snapshot snapshot;if(DecodeSnapshot(Schema(),bytes,snapshot)!=SnapshotError::None)return GeneratedCodecResult::InvalidSnapshot;Value staged{};staged.id=snapshot.id;staged.present.fill(false);']
    for f in fields:lines.append('staged.value.'+f['member']+'={};')
    lines.append('for(const auto& field:snapshot.fields){switch(field.id){')
    for k,f in enumerate(fields):
        value='staged.value.'+f['member'];q=f['quantization'];fq=f.get('floating_quantization')
        lines.append(f'case {f["id"]}:{{staged.present[{k}]=true;')
        if fq:
            lines.append(f'if(DecodeFloatingQuantizedField(Schema(),field,{floating_options(fq)},{value})!=QuantizedFieldError::None)return GeneratedCodecResult::InvalidSnapshot;')
        elif q:
            lines.append('std::int64_t value{};if(DecodeQuantizedField(Schema(),field,value)!=QuantizedFieldError::None)return GeneratedCodecResult::InvalidSnapshot;')
            lines.append(value+'='+('static_cast<std::uint64_t>(value)' if f['wire']=='unsigned' else 'value')+';')
        elif f['wire']=='boolean':lines.append(f'if(!generated_detail::Boolean(field,{value}))return GeneratedCodecResult::InvalidSnapshot;')
        elif f['wire']=='utf8':lines.append(f'if(field.payload.size()>{f["maximum_bytes"]}U)return GeneratedCodecResult::Capacity;if(!generated_detail::Utf8(field,{value}))return GeneratedCodecResult::InvalidSnapshot;')
        elif f['wire'].startswith('float'):lines.append(f'if(!generated_detail::Floating(field,{value}))return GeneratedCodecResult::InvalidSnapshot;')
        elif f['wire']=='bytes':lines.append(f'if(field.payload.size()>{f["maximum_bytes"]}U)return GeneratedCodecResult::Capacity;{value}=field.payload;')
        else:
            lines.append('std::uint64_t value{};if(!generated_detail::Scalar(field,value))return GeneratedCodecResult::InvalidSnapshot;')
            lines.append(value+'='+('std::bit_cast<std::int64_t>(value)' if f['wire']=='signed' else 'value')+';')
        lines.append('break;}')
    lines += ['default:return GeneratedCodecResult::InvalidSnapshot;}}staged.unknown=std::move(snapshot.unknown_fields);output=std::move(staged);return GeneratedCodecResult::None;}', '};']
    # Brace every emitted early-return guard; adjacent staged statements must remain
    # unambiguous under the consumer's normal -Werror warning policy.
    text='\n'.join(lines)
    return re.sub(r'\bif\(([^;\n]*?)\)return ([A-Za-z_][A-Za-z0-9_:]*);',r'if(\1){return \2;}',text)

def generate(metadata,bindings):
    model=normalize(metadata,bindings);digest=hashlib.sha256(canonical(model)).hexdigest()
    text='// Generated by nexora-replication-codegen-v1. Do not edit.\n#pragma once\n#include "Nexora/Network/GeneratedReplication.h"\n#include "'+model['header']+'"\nnamespace nexora::network::generated {\n'
    if 'rpc_registry' in model:
        text=text.replace('namespace nexora::network::generated {\n','#include "Nexora/Network/RpcDispatch.h"\nnamespace nexora::network::generated {\n')
    text+='\n'.join(emit_codec(codec,digest) for codec in model['codecs'])
    if 'rpc_registry' in model:text+='\n'+emit_rpc(model['rpc_registry'])
    text+='\n} // namespace nexora::network::generated\n'
    encoded=text.encode('ascii');need(len(encoded)<=MAX_OUTPUT,'generated output exceeds bound')
    return encoded

def no_duplicates(pairs):
    result={}
    for key,value in pairs:
        need(key not in result,'duplicate JSON key');result[key]=value
    return result

def read(path):
    with path.open('rb') as source:data=source.read(MAX_INPUT+1)
    need(len(data)<=MAX_INPUT,'input exceeds byte bound')
    return json.loads(data,object_pairs_hook=no_duplicates)

def publish(path,data):
    need(len(data)<=MAX_OUTPUT,'output exceeds byte bound')
    path.parent.mkdir(parents=True,exist_ok=True)
    fd,temporary=tempfile.mkstemp(prefix='.'+path.name+'.',suffix='.tmp',dir=path.parent)
    try:
        with os.fdopen(fd,'wb') as target:target.write(data)
        os.replace(temporary,path)
    finally:
        Path(temporary).unlink(missing_ok=True)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reflection',type=Path,required=True);parser.add_argument('--bindings',type=Path,required=True);parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args();output=generate(read(args.reflection),read(args.bindings));publish(args.output,output)
    print(json.dumps(dict(generator='nexora-replication-codegen-v1',sha256=hashlib.sha256(output).hexdigest(),bytes=len(output)),sort_keys=True))
if __name__=='__main__':
    try:main()
    except (ValueError,OSError,RecursionError) as error:raise SystemExit(str(error)) from None
